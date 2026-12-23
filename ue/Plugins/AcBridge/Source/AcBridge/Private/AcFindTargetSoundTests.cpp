#include "AcFindTargetSound.h"
#include "AcTestScratch.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcFindTarget.h"
#include "AcFindTargetDomain.h"
#include "AcRuntimeSound.h"
#include "MattekarPlayerSettings.h"

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace AcFindTargetSoundTests
{
	static void PutU16(TArray<uint8>& Bytes, const uint32 Value)
	{
		Bytes.Add(static_cast<uint8>(Value & 0xFF));
		Bytes.Add(static_cast<uint8>((Value >> 8) & 0xFF));
	}

	static void PutU32(TArray<uint8>& Bytes, const uint32 Value)
	{
		PutU16(Bytes, Value & 0xFFFF);
		PutU16(Bytes, Value >> 16);
	}

	static void PutTag(TArray<uint8>& Bytes, const char* Tag)
	{
		Bytes.Append(reinterpret_cast<const uint8*>(Tag), 4);
	}

	/** A WAV of Frames silent frames in this format. */
	static TArray<uint8> MakeWave(const uint32 FormatTag, const uint32 Channels, const uint32 Rate, const uint32 Bits,
		const uint32 Frames)
	{
		const uint32 BlockAlign = Channels * Bits / 8;
		const uint32 DataBytes = Frames * BlockAlign;
		TArray<uint8> Bytes;
		PutTag(Bytes, "RIFF");
		PutU32(Bytes, 36 + DataBytes);
		PutTag(Bytes, "WAVE");
		PutTag(Bytes, "fmt ");
		PutU32(Bytes, 16);
		PutU16(Bytes, FormatTag);
		PutU16(Bytes, Channels);
		PutU32(Bytes, Rate);
		PutU32(Bytes, Rate * BlockAlign);
		PutU16(Bytes, BlockAlign);
		PutU16(Bytes, Bits);
		PutTag(Bytes, "data");
		PutU32(Bytes, DataBytes);
		Bytes.AddZeroed(DataBytes);
		return Bytes;
	}
}

// find_target.md "Options and saved state": a whole PCM 16-bit WAV, mono or stereo, 8 to 48 kHz, up to 10 s and 1 MiB.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetSoundFileTest,
	"Mattekar.UI.FindTarget.Sound.Files",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetSoundFileTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcFindTargetSound;
	using AcFindTargetSoundTests::MakeWave;
	FAcRuntimeSoundData Data;
	TestTrue(TEXT("a mono 22 kHz chime is used"),
		ReadWave(MakeWave(1, 1, 22050, 16, 11025), Data) == EWaveResult::Usable && Data.NumChannels == 1 &&
		Data.SampleRate == 22050 && Data.FrameCount == 11025 && Data.Pcm.Num() == 11025);
	TestTrue(TEXT("stereo at 48 kHz is used"), ReadWave(MakeWave(1, 2, 48000, 16, 4800), Data) == EWaveResult::Usable);
	TestTrue(TEXT("8-bit is refused"), ReadWave(MakeWave(1, 1, 22050, 8, 100), Data) == EWaveResult::NotPcmWave);
	TestTrue(TEXT("float is refused"), ReadWave(MakeWave(3, 1, 22050, 32, 100), Data) == EWaveResult::NotPcmWave);
	TestTrue(TEXT("96 kHz is refused"), ReadWave(MakeWave(1, 1, 96000, 16, 100), Data) == EWaveResult::NotPcmWave);
	TestTrue(TEXT("6 kHz is refused"), ReadWave(MakeWave(1, 1, 6000, 16, 100), Data) == EWaveResult::NotPcmWave);
	TestTrue(TEXT("three channels are refused"), ReadWave(MakeWave(1, 3, 22050, 16, 100), Data) == EWaveResult::NotPcmWave);
	TestTrue(TEXT("past 10 seconds is refused"), ReadWave(MakeWave(1, 1, 8000, 16, 80001), Data) == EWaveResult::TooLong);
	TestTrue(TEXT("10 seconds is used"), ReadWave(MakeWave(1, 1, 8000, 16, 80000), Data) == EWaveResult::Usable);
	TestTrue(TEXT("past 1 MiB is refused"), ReadWave(MakeWave(1, 2, 48000, 16, 270000), Data) == EWaveResult::TooLarge);
	TArray<uint8> Cut = MakeWave(1, 1, 22050, 16, 1000);
	Cut.SetNum(Cut.Num() - 100);
	TestTrue(TEXT("a cut-off file is refused"), ReadWave(Cut, Data) == EWaveResult::NotPcmWave);
	TestTrue(TEXT("text is refused"), ReadWave(TArray<uint8>({'h', 'i'}), Data) == EWaveResult::NotPcmWave);
	TArray<uint8> Huge = MakeWave(1, 1, 22050, 16, 100);
	Huge[40] = Huge[41] = Huge[42] = Huge[43] = 0xFF;
	TestTrue(TEXT("a data chunk claiming 4 GB is refused"), ReadWave(Huge, Data) == EWaveResult::NotPcmWave);
	TArray<uint8> ShortFormat = MakeWave(1, 1, 22050, 16, 100);
	ShortFormat[16] = 8;
	TestTrue(TEXT("a fmt chunk too short to hold a format is refused"),
		ReadWave(ShortFormat, Data) == EWaveResult::NotPcmWave);
	TArray<uint8> NoData = MakeWave(1, 1, 22050, 16, 0);
	NoData.SetNum(36);
	TestTrue(TEXT("no data chunk is refused"), ReadWave(NoData, Data) == EWaveResult::NotPcmWave);
	// A chunk of odd size before fmt, padded to even, and data before fmt: both read.
	TArray<uint8> Reordered = MakeWave(1, 2, 44100, 16, 10);
	TArray<uint8> Extra;
	Extra.Append(reinterpret_cast<const uint8*>("LIST"), 4);
	Extra.Append({3, 0, 0, 0, 'a', 'b', 'c', 0});
	TArray<uint8> FormatChunk(Reordered.GetData() + 12, 24);
	TArray<uint8> DataChunk(Reordered.GetData() + 36, Reordered.Num() - 36);
	Reordered.SetNum(12);
	Reordered.Append(Extra);
	Reordered.Append(DataChunk);
	Reordered.Append(FormatChunk);
	const uint32 RiffLength = static_cast<uint32>(Reordered.Num() - 8);
	FMemory::Memcpy(Reordered.GetData() + 4, &RiffLength, 4);
	TestTrue(TEXT("padded chunks in any order are read"),
		ReadWave(Reordered, Data) == EWaveResult::Usable && Data.NumChannels == 2 && Data.FrameCount == 10);
	TArray<uint8> LongRiff = MakeWave(1, 1, 22050, 16, 100);
	LongRiff[4] = static_cast<uint8>(LongRiff[4] + 2);
	TestTrue(TEXT("a container claiming more than the file is refused"), ReadWave(LongRiff, Data) == EWaveResult::NotPcmWave);
	TArray<uint8> Unpadded = Reordered;
	Unpadded.RemoveAt(12 + 8 + 3);
	const uint32 UnpaddedLength = static_cast<uint32>(Unpadded.Num() - 8);
	FMemory::Memcpy(Unpadded.GetData() + 4, &UnpaddedLength, 4);
	TestTrue(TEXT("an odd chunk missing its padding is refused"), ReadWave(Unpadded, Data) == EWaveResult::NotPcmWave);
	TArray<uint8> Bytes;
	TestTrue(TEXT("a missing file is unreadable"),
		ReadWaveFile(FPaths::Combine(AcTestScratch::Dir(), TEXT("no-such-sound.wav")), Data, Bytes) ==
		EWaveResult::Unreadable);
	for (const EWaveResult Result : {EWaveResult::Unreadable, EWaveResult::TooLarge, EWaveResult::NotPcmWave,
		EWaveResult::TooLong})
	{
		TestFalse(TEXT("every refusal says why"), DescribeRefusal(Result).IsEmpty());
	}
	return true;
}

// find_target.md "World marks": 0.35 m over the body's top (at least 0.30 m tall), else 2.2 m over the position.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetWorldMarkTest,
	"Mattekar.UI.FindTarget.WorldMarks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetWorldMarkTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using AcFindTarget::PlaceWorldMark;
	const FVector Position(1000.0, 2000.0, 50.0);
	TestTrue(TEXT("over a 1.8 m body"), PlaceWorldMark(true, FVector(980.0, 1990.0, 50.0),
		FVector(1020.0, 2010.0, 230.0), Position).Equals(FVector(1000.0, 2000.0, 265.0)));
	TestTrue(TEXT("a flat model counts as 0.30 m tall"), PlaceWorldMark(true, FVector(990.0, 1990.0, 50.0),
		FVector(1010.0, 2010.0, 55.0), Position).Equals(FVector(1000.0, 2000.0, 115.0)));
	TestTrue(TEXT("no model: 2.2 m over the position"),
		PlaceWorldMark(false, FVector::ZeroVector, FVector::ZeroVector, Position).Equals(FVector(1000.0, 2000.0, 270.0)));
	return true;
}

// find_target.md "Options and saved state": a chosen sound is the client's own copy, kept beside the list; a refused
// file changes nothing; Use Default goes back to the chime. "Alerts": the sound plays once per look that finds new
// targets, never for one already known.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetSoundStoreTest,
	"Mattekar.UI.FindTarget.Sound.Store",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetSoundStoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Directory = FPaths::Combine(AcTestScratch::Dir(), TEXT("FindTargetSound"),
		FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	};
	UMattekarPlayerSettings* Settings = UMattekarPlayerSettings::Get();
	const bool bWasEnabled = Settings->GetEnableFindTarget();
	Settings->SetEnableFindTarget(true);
	ON_SCOPE_EXIT
	{
		UMattekarPlayerSettings::Get()->SetEnableFindTarget(bWasEnabled);
	};
	const FString Path = FPaths::Combine(Directory, TEXT("00000001.json"));
	const FString Chosen = FPaths::Combine(Directory, TEXT("Picked"), TEXT("Bell.wav"));
	FFileHelper::SaveArrayToFile(AcFindTargetSoundTests::MakeWave(1, 1, 22050, 16, 2205), *Chosen);
	const FString Wrong = FPaths::Combine(Directory, TEXT("Picked"), TEXT("Loud.wav"));
	FFileHelper::SaveArrayToFile(AcFindTargetSoundTests::MakeWave(1, 1, 96000, 16, 100), *Wrong);

	UAcFindTargetDomain* Domain = NewObject<UAcFindTargetDomain>();
	Domain->UseStoreForTesting(1, Path);
	TestTrue(TEXT("the default chime at first"), Domain->GetOptions().SoundName.IsEmpty() && !Domain->HasSoundLoaded());
	TestFalse(TEXT("a refused file is not used"), Domain->UseSoundFile(Wrong));
	TestFalse(TEXT("and says why"), Domain->GetSoundMessage().IsEmpty());
	TestTrue(TEXT("and changes nothing"), Domain->GetOptions().SoundName.IsEmpty() && !Domain->HasSoundLoaded());
	TestTrue(TEXT("a usable file is used"), Domain->UseSoundFile(Chosen));
	TestTrue(TEXT("by its name, the message gone"), Domain->GetOptions().SoundName == TEXT("Bell.wav") &&
		Domain->HasSoundLoaded() && Domain->GetSoundMessage().IsEmpty());
	const FString Copy = FPaths::ChangeExtension(Path, TEXT("wav"));
	TestTrue(TEXT("the client keeps its own copy"), FPaths::FileExists(Copy));
	IFileManager::Get().Delete(*Chosen);

	UAcFindTargetDomain* Reader = NewObject<UAcFindTargetDomain>();
	Reader->UseStoreForTesting(1, Path);
	TestTrue(TEXT("the copy plays after the original has gone"),
		Reader->GetOptions().SoundName == TEXT("Bell.wav") && Reader->HasSoundLoaded());

	AcFindTarget::FOptions Options = Reader->GetOptions();
	Options.bSoundAlert = true;
	Reader->SetOptions(Options);
	Reader->AddWatchName(TEXT("Drudge"), false);
	TArray<AcFindTarget::FCandidate> Candidates;
	Candidates.Add({0x50000001, TEXT("Drudge Skulker"), FVector(10.0, 0.0, 0.0)});
	Reader->LookForTesting(0.0, Candidates);
	TestEqual(TEXT("a look that finds a new target plays the sound"), Reader->GetAlertSoundsForTesting(), 1);
	Reader->LookForTesting(0.5, Candidates);
	TestEqual(TEXT("one already found does not"), Reader->GetAlertSoundsForTesting(), 1);
	Candidates.Add({0x50000002, TEXT("Drudge Slinker"), FVector(12.0, 0.0, 0.0)});
	Candidates.Add({0x50000003, TEXT("Drudge Prowler"), FVector(14.0, 0.0, 0.0)});
	Reader->LookForTesting(1.0, Candidates);
	TestEqual(TEXT("two new in one look play it once"), Reader->GetAlertSoundsForTesting(), 2);
	Reader->TestSound();
	TestEqual(TEXT("Test plays it"), Reader->GetAlertSoundsForTesting(), 3);

	// A dialog opened for one character answers after another has loaded: the answer is dropped.
	FFileHelper::SaveArrayToFile(AcFindTargetSoundTests::MakeWave(1, 1, 22050, 16, 2205), *Chosen);
	UAcFindTargetDomain* Chooser = NewObject<UAcFindTargetDomain>();
	Chooser->UseStoreForTesting(7, FPaths::Combine(Directory, TEXT("00000007.json")));
	const int32 Stale = Chooser->BeginChooseSoundForTesting();
	Chooser->UseStoreForTesting(8, FPaths::Combine(Directory, TEXT("00000008.json")));
	TestFalse(TEXT("another character closes the request"), Chooser->IsChoosingSound());
	Chooser->FinishChoosingSoundForTesting(Stale, Chosen);
	TestTrue(TEXT("and its late answer is not this character's sound"), Chooser->GetOptions().SoundName.IsEmpty());
	const int32 Current = Chooser->BeginChooseSoundForTesting();
	Chooser->FinishChoosingSoundForTesting(Current, Chosen);
	TestTrue(TEXT("the open request's answer is used"), Chooser->GetOptions().SoundName == TEXT("Bell.wav") &&
		!Chooser->IsChoosingSound());

	Reader->UseDefaultSound();
	TestTrue(TEXT("Use Default goes back to the chime"), Reader->GetOptions().SoundName.IsEmpty() &&
		!Reader->HasSoundLoaded());
	TestFalse(TEXT("and drops the copy"), FPaths::FileExists(Copy));

	IFileManager::Get().Delete(*Copy);
	Domain->UseSoundFile(Wrong);
	FFileHelper::SaveArrayToFile(AcFindTargetSoundTests::MakeWave(1, 1, 22050, 16, 2205), *Chosen);
	Domain->UseSoundFile(Chosen);
	IFileManager::Get().Delete(*Copy);
	AddExpectedMessage(TEXT("can no longer be read"), EAutomationExpectedMessageFlags::Contains, 1);
	Reader->UseStoreForTesting(1, Path);
	TestTrue(TEXT("a copy that can no longer be read keeps the name and plays nothing"),
		Reader->GetOptions().SoundName == TEXT("Bell.wav") && !Reader->HasSoundLoaded());
	return true;
}

#endif
