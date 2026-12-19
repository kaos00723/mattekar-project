#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Templates/Function.h"

struct FAcRuntimeSoundData;

/**
 * #8743: Find Target's chosen alert sound (find_target.md "Options and saved state"): which WAV files it takes, and
 * the file dialog that picks one without stopping the game.
 */
namespace AcFindTargetSound
{
	/** A whole PCM 16-bit WAV, mono or stereo, 8 to 48 kHz, up to 10 seconds and 1 MiB. */
	inline constexpr int64 MaxFileBytes = 1024 * 1024;
	inline constexpr int32 MinSampleRate = 8000;
	inline constexpr int32 MaxSampleRate = 48000;
	inline constexpr double MaxSeconds = 10.0;

	enum class EWaveResult : uint8
	{
		Usable,
		Unreadable,
		TooLarge,
		NotPcmWave,
		TooLong,
	};

	/** Read Bytes as an alert sound into Out (filled only when it is Usable). */
	EWaveResult ReadWave(TConstArrayView<uint8> Bytes, FAcRuntimeSoundData& Out);
	/** Read the file at Path as an alert sound; OutBytes gets the whole file when it is Usable. */
	EWaveResult ReadWaveFile(const FString& Path, FAcRuntimeSoundData& Out, TArray<uint8>& OutBytes);
	/** Why a file was refused, for the window's footer (empty for Usable). */
	FText DescribeRefusal(EWaveResult Result);

	/**
	 * Open the system's file dialog for a WAV file on a thread of its own, so the game runs on while it is open.
	 * OnChosen runs on the game thread with the chosen path, or empty on a cancel. False (OnChosen never runs) where
	 * this platform has no such dialog.
	 */
	bool ChooseWaveFile(TUniqueFunction<void(const FString&)> OnChosen);
}
