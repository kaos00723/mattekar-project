#include "AcFindTargetSound.h"

#include "AcRuntimeSound.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include <objbase.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#define LOCTEXT_NAMESPACE "MattekarFindTarget"

static uint32 ReadLittle16(const uint8* Data)
{
	return static_cast<uint32>(Data[0]) | (static_cast<uint32>(Data[1]) << 8);
}

static uint32 ReadLittle32(const uint8* Data)
{
	return ReadLittle16(Data) | (ReadLittle16(Data + 2) << 16);
}

AcFindTargetSound::EWaveResult AcFindTargetSound::ReadWave(const TConstArrayView<uint8> Bytes, FAcRuntimeSoundData& Out)
{
	if (Bytes.Num() > MaxFileBytes)
	{
		return EWaveResult::TooLarge;
	}
	// A RIFF WAVE walked chunk by chunk, every read bounded by the container's declared end, which must lie inside the
	// file: a fmt chunk and a data chunk lying whole inside it (a cut-off file is refused, not shortened).
	const int64 Size = Bytes.Num();
	const uint8* Data = Bytes.GetData();
	if (Size < 12 || FMemory::Memcmp(Data, "RIFF", 4) != 0 || FMemory::Memcmp(Data + 8, "WAVE", 4) != 0)
	{
		return EWaveResult::NotPcmWave;
	}
	const int64 End = 8 + static_cast<int64>(ReadLittle32(Data + 4));
	if (End > Size)
	{
		return EWaveResult::NotPcmWave;
	}
	const uint8* Format = nullptr;
	const uint8* Samples = nullptr;
	int64 SampleBytes = 0;
	for (int64 Offset = 12; Offset + 8 <= End;)
	{
		const int64 ChunkSize = ReadLittle32(Data + Offset + 4);
		const int64 Body = Offset + 8;
		// The chunk and its even padding lie inside the container.
		if (ChunkSize + (ChunkSize & 1) > End - Body)
		{
			return EWaveResult::NotPcmWave;
		}
		if (FMemory::Memcmp(Data + Offset, "fmt ", 4) == 0)
		{
			if (ChunkSize < 16)
			{
				return EWaveResult::NotPcmWave;
			}
			Format = Data + Body;
		}
		else if (FMemory::Memcmp(Data + Offset, "data", 4) == 0)
		{
			Samples = Data + Body;
			SampleBytes = ChunkSize;
		}
		// Chunks are padded to an even size.
		Offset = Body + ChunkSize + (ChunkSize & 1);
	}
	if (!Format || !Samples)
	{
		return EWaveResult::NotPcmWave;
	}
	const uint32 FormatTag = ReadLittle16(Format);
	const uint32 Channels = ReadLittle16(Format + 2);
	const uint32 Rate = ReadLittle32(Format + 4);
	const uint32 Bits = ReadLittle16(Format + 14);
	if (FormatTag != 1 || Channels < 1 || Channels > 2 || Bits != 16 || Rate < static_cast<uint32>(MinSampleRate) ||
		Rate > static_cast<uint32>(MaxSampleRate) || SampleBytes < 2 * static_cast<int64>(Channels) ||
		SampleBytes % (2 * Channels) != 0)
	{
		return EWaveResult::NotPcmWave;
	}
	const int32 Frames = static_cast<int32>(SampleBytes / (2 * Channels));
	if (static_cast<double>(Frames) / Rate > MaxSeconds)
	{
		return EWaveResult::TooLong;
	}
	Out.SampleRate = static_cast<int32>(Rate);
	Out.NumChannels = static_cast<int32>(Channels);
	Out.FrameCount = Frames;
	Out.WaveId = 0;
	Out.Pcm.SetNumUninitialized(Frames * static_cast<int32>(Channels));
	for (int32 Index = 0; Index < Out.Pcm.Num(); ++Index)
	{
		Out.Pcm[Index] = static_cast<int16>(static_cast<uint16>(ReadLittle16(Samples + Index * 2)));
	}
	return EWaveResult::Usable;
}

AcFindTargetSound::EWaveResult AcFindTargetSound::ReadWaveFile(const FString& Path, FAcRuntimeSoundData& Out,
	TArray<uint8>& OutBytes)
{
	OutBytes.Reset();
	const int64 Size = IFileManager::Get().FileSize(*Path);
	if (Size < 0)
	{
		return EWaveResult::Unreadable;
	}
	if (Size > MaxFileBytes)
	{
		return EWaveResult::TooLarge;
	}
	if (!FFileHelper::LoadFileToArray(OutBytes, *Path))
	{
		OutBytes.Reset();
		return EWaveResult::Unreadable;
	}
	const EWaveResult Result = ReadWave(OutBytes, Out);
	if (Result != EWaveResult::Usable)
	{
		OutBytes.Reset();
	}
	return Result;
}

FText AcFindTargetSound::DescribeRefusal(const EWaveResult Result)
{
	switch (Result)
	{
	case EWaveResult::Unreadable:
		return LOCTEXT("SoundUnreadable", "That file couldn't be read. The sound is unchanged.");
	case EWaveResult::TooLarge:
		return LOCTEXT("SoundTooLarge", "That file is larger than 1 MB. The sound is unchanged.");
	case EWaveResult::NotPcmWave:
		return LOCTEXT("SoundNotPcm",
			"Choose a 16-bit PCM WAV file, mono or stereo, 8 to 48 kHz. The sound is unchanged.");
	case EWaveResult::TooLong:
		return LOCTEXT("SoundTooLong", "That sound is longer than 10 seconds. The sound is unchanged.");
	default:
		return FText::GetEmpty();
	}
}

bool AcFindTargetSound::ChooseWaveFile(TUniqueFunction<void(const FString&)> OnChosen)
{
#if PLATFORM_WINDOWS
	const FString Title = LOCTEXT("ChooseSoundTitle", "Choose Sound").ToString();
	Async(EAsyncExecution::Thread, [OnChosen = MoveTemp(OnChosen), Title]() mutable
	{
		// The dialog has no owner, so the game's window stays live; the shell's parts of it want COM on this thread.
		const HRESULT Com = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		WCHAR Path[4096] = {};
		OPENFILENAMEW Dialog{};
		Dialog.lStructSize = sizeof(Dialog);
		Dialog.hwndOwner = nullptr;
		Dialog.lpstrFilter = L"WAV files (*.wav)\0*.wav\0";
		Dialog.lpstrFile = Path;
		Dialog.nMaxFile = UE_ARRAY_COUNT(Path);
		Dialog.lpstrTitle = *Title;
		Dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_HIDEREADONLY;
		FString Chosen;
		if (::GetOpenFileNameW(&Dialog))
		{
			Chosen = FString(Path);
		}
		if (SUCCEEDED(Com))
		{
			::CoUninitialize();
		}
		AsyncTask(ENamedThreads::GameThread, [OnChosen = MoveTemp(OnChosen), Chosen = MoveTemp(Chosen)]() mutable
		{
			OnChosen(Chosen);
		});
	});
	return true;
#else
	(void)OnChosen;
	return false;
#endif
}

#undef LOCTEXT_NAMESPACE
