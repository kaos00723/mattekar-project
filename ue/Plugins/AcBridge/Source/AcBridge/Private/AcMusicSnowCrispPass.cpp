#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Snow's bright sunlit frozen-pass track, "Crisp Pass": 4/4 at quarter = 96 in D Mixolydian
// (RootMidi = 50), four sixteen-bar statements (160 s) plus four rest bars (10 s). Zero-stretch
// Strumstick and ConcertHarp stride under noble Horn and soaring ConcertFlute, warmed in Part B
// by zero-stretch Nordic ButtonAccordion pad swells, FolkHarpLow roots, GiantHandDrum and
// FrameDrumSmall. Under threat D Mixolydian darkens into clean D-minor chord voicings and
// melodies (avoiding Eb-vs-A tritones) that keep strumstick, harp and zero-stretch open-fifth
// accordion pads full alongside combat drives and stingers; FolkHarpLow ducks to 55%, ambient
// drums drop to 40%, and heavy creatures omit FolkHarpLow and GiantHandDrum.

namespace
{
	struct FAcPassChord
	{
		int32 FolkHarp;
		int32 Strum[4];
		int32 Harp[4];
		int32 Accordion[2];
	};

	struct FAcPassStatement
	{
		// Strumstick, harp and light drums drive Part A alone; flute and accordion glide in on Part B.
		bool bInterlude;
		// Swap Part A and Part B between Horn and ConcertFlute.
		bool bSwap;
		// Full alpine stride with closing Horn + Flute reunion.
		bool bFull;
		float Energy;
	};
}

// D Mixolydian chords relative to D3 (MIDI 50): D, C, G, A(open).
// ButtonAccordion roots [62, 64, 66, 67, 69, 72, 74] -> offsets {12, 14, 16, 17, 19, 22, 24} are all 0 st!
static constexpr FAcPassChord PassChords[] =
{
	{-12, {0, 7, 12, 16}, {0, 7, 12, 16}, {12, 16}},   // D
	{-2, {5, 10, 14, 17}, {-2, 5, 10, 14}, {14, 22}},  // C
	{-7, {5, 9, 12, 17}, {-7, 0, 5, 9}, {12, 17}},     // G
	{-5, {7, 14, 19, 14}, {-5, 2, 7, 14}, {14, 19}}    // A(open)
};
// Clean D-minor/Phrygian combat voicings (replaces A-Eb tritone and keeps zero-stretch D-A/G-D accordion body).
static constexpr FAcPassChord PassDarkChords[] =
{
	{-12, {0, 7, 12, 15}, {0, 7, 12, 15}, {12, 19}},   // Dm
	{-14, {5, 10, 12, 17}, {-2, 5, 10, 12}, {12, 22}}, // C5/open
	{-7, {5, 8, 12, 17}, {-7, 0, 5, 8}, {12, 17}},     // Gm
	{-12, {0, 7, 12, 19}, {0, 7, 10, 15}, {12, 19}}    // Dm open (replaces A-Eb tritone)
};
enum : int32 { PassD, PassC, PassG, PassA };

static constexpr int32 PassHarmony[16] =
{
	PassD, PassC, PassG, PassD, PassG, PassD, PassC, PassA,
	PassG, PassA, PassD, PassG, PassC, PassG, PassA, PassD
};

// Heroic French Horn Part A melody (bars 0-7, steps 0..63), relative to D3 (50) (middle register 50..62).
static constexpr FAcLandscapeNote PassPartAHorn[] =
{
	{0, 0, 3}, {3, 4, 2}, {5, 7, 3},
	{8, 10, 4}, {12, 7, 2}, {14, 5, 2},
	{16, 5, 3}, {19, 9, 2}, {21, 12, 3},
	{24, 7, 6},
	{32, 9, 3}, {35, 12, 2}, {37, 9, 3},
	{40, 7, 3}, {43, 4, 2}, {45, 7, 3},
	{48, 10, 3}, {51, 9, 2}, {53, 7, 3},
	{56, 7, 6}
};

// Warm Horn closing cadence on bars 14-15 (steps 112..127).
static constexpr FAcLandscapeNote PassHornClose[] =
{
	{112, 7, 4}, {116, 5, 2}, {118, 4, 2},
	{120, 0, 8}
};

// Soaring bright ConcertFlute Part B melody (bars 8-15, steps 64..127), relative to D3 (50).
static constexpr FAcLandscapeNote PassPartBFlute[] =
{
	{64, 24, 3}, {67, 29, 2}, {69, 28, 3},
	{72, 26, 3}, {75, 24, 2}, {77, 26, 3},
	{80, 28, 3}, {83, 31, 2}, {85, 28, 3},
	{88, 29, 4}, {92, 24, 4},
	{96, 26, 3}, {99, 22, 2}, {101, 24, 3},
	{104, 29, 3}, {107, 28, 2}, {109, 24, 3},
	{112, 26, 3}, {115, 24, 2}, {117, 22, 2}, {119, 21, 1},
	{120, 24, 8}
};

// Four sixteen-bar statements (160 s) plus four rest bars (10 s).
static constexpr FAcPassStatement PassPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, true, 0.98f},
	{true, false, false, 0.78f},
	{false, false, true, 0.94f}
};
static_assert(UE_ARRAY_COUNT(PassPlan) == AcSnowCrispPassTrack.Statements);

static constexpr float PassUnitDb[8] = {0.0f, -2.5f, -1.5f, -2.2f, -0.8f, -2.4f, -1.4f, -2.4f};
static constexpr float PassPhraseDb[4] = {0.0f, -1.0f, -0.5f, -1.4f};
static constexpr float PassClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

static int32 PassPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under threat F-sharp and B lower into D minor while E lifts to F (avoiding Eb5-vs-A tritones).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	const bool bLower = PitchClass == 4 || PitchClass == 9;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddSnowCrispPass(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcSnowCrispPassTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcPassStatement& Plan = PassPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 15;
	const float Fade = Position.bClosing && StatementBar >= 12 ? PassClosingFade[StatementBar - 12] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (PassUnitDb[Unit] + PassPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 8.0f * EighthSeconds();
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float PassMakeup = 0.89f;

	const int32 ChordIdx = PassHarmony[StatementBar];
	const FAcPassChord& Chord = bDarkMode ? PassDarkChords[ChordIdx] : PassChords[ChordIdx];

	// FolkHarpLow roots (yields to heavy creatures; ducks to 55% in combat).
	if (!bHeavy && (Unit == 0 || (!bLastBar && Unit == 4)))
	{
		const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.06f);
		const float BassScale = bDarkMode ? 0.55f : 1.0f;
		AddVoice(ETimbre::FolkHarpLow, Chord.FolkHarp,
			0.046f * (Unit == 0 ? 1.0f : 0.74f) * Level * BassScale * PassMakeup * Touch.Lift,
			4.2f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Crisp zero-stretch Strumstick stride (units 0, 2, 3, 4, 6, 7).
	if (!bLastBar)
	{
		int32 StrumIdx = -1;
		float Weight = 0.0f;
		if (Unit == 0) { StrumIdx = 0; Weight = 1.00f; }
		else if (Unit == 2) { StrumIdx = 1; Weight = 0.72f; }
		else if (Unit == 3) { StrumIdx = 2; Weight = 0.85f; }
		else if (Unit == 4) { StrumIdx = 3; Weight = 0.82f; }
		else if (Unit == 6) { StrumIdx = 2; Weight = 0.74f; }
		else if (Unit == 7) { StrumIdx = 1; Weight = 0.58f; }
		if (StrumIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(2, 0.008f, 0.08f);
			AddVoice(ETimbre::Strumstick, Chord.Strum[StrumIdx],
				0.036f * Weight * Level * PassMakeup * Touch.Lift, 2.0f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::Strumstick, 12, 0.038f * Plan.Energy * Fade * PassMakeup,
			4.5f * EighthSeconds(), -0.22f, true, ELayer::Ambient);
	}

	// ConcertHarp bright counter-arpeggio (units 0, 2, 4, 6).
	if (!bLastBar)
	{
		if (Unit % 2 == 0)
		{
			static constexpr int32 HarpOrder[4] = {0, 2, 3, 1};
			static constexpr float HarpWeights[4] = {0.90f, 0.76f, 0.82f, 0.68f};
			const int32 Idx = Unit / 2;
			const FHumanTouch Touch = GetHumanTouch(3, 0.010f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[HarpOrder[Idx]],
				0.034f * HarpWeights[Idx] * Level * PassMakeup * Touch.Lift, 3.2f * EighthSeconds(),
				0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 || Unit == 1 || Unit == 2 || Unit == 4)
	{
		static constexpr int32 CloseHarp[4] = {0, 7, 12, 19};
		static constexpr float CloseWeights[4] = {0.95f, 0.78f, 0.84f, 0.76f};
		const int32 Idx = Unit == 4 ? 3 : Unit;
		AddVoice(ETimbre::ConcertHarp, CloseHarp[Idx],
			0.036f * CloseWeights[Idx] * Plan.Energy * Fade * PassMakeup, 5.5f * EighthSeconds(),
			0.22f, true, ELayer::Ambient);
	}

	// Warm zero-stretch Nordic ButtonAccordion pad in Part B (open D-A/G-D fifths under threat).
	if (Unit == 0 && StatementBar >= 8)
	{
		const float PadGain = bDarkMode ? 0.024f : 0.015f;
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Pad = GetHumanTouch(4 + Voice, 0.02f, 0.06f);
			const int32 Pitch = bLastBar && Voice == 1 ? 19 : Chord.Accordion[Voice];
			AddVoice(ETimbre::ButtonAccordion, Pitch,
				PadGain * Plan.Energy * Fade * PassMakeup * Pad.Lift, BarSeconds + 0.20f,
				Voice == 0 ? -0.28f : 0.28f, true, ELayer::Ambient, Pad.LateSeconds, 0.25f);
		}
	}

	// Horn and ConcertFlute trading Part A and Part B (Horn rests in interlude; Flute enters Part B).
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : PassPartAHorn)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.06f);
				if (Plan.bSwap)
				{
					// ConcertFlute takes Part A one octave up (D3..D4 -> D4..D5, +12).
					AddVoice(ETimbre::ConcertFlute, PassPitch(Note.Semitones + 12, bDarkMode),
						0.052f * Level * PassMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.20f,
						-0.12f, true, ELayer::Ambient, Touch.LateSeconds, 0.035f);
				}
				else
				{
					AddVoice(ETimbre::Horn, PassPitch(Note.Semitones, bDarkMode),
						0.056f * Level * PassMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.22f,
						-0.12f, true, ELayer::Ambient, Touch.LateSeconds, 0.055f);
				}
				break;
			}
		}
	}

	for (const FAcLandscapeNote& Note : PassPartBFlute)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.06f);
			if (Plan.bSwap && !Plan.bInterlude)
			{
				// Horn takes Part B two octaves lower (B4..A5 -> B2..A3, -24, keeping Horn inside MIDI 38..62).
				AddVoice(ETimbre::Horn, PassPitch(Note.Semitones - 24, bDarkMode),
					0.054f * Level * PassMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.24f,
					0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.055f);
			}
			else
			{
				AddVoice(ETimbre::ConcertFlute, PassPitch(Note.Semitones, bDarkMode),
					(Plan.bInterlude ? 0.044f : 0.054f) * Level * PassMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, 0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.032f);
			}
			break;
		}
	}

	if (!Plan.bInterlude && (!Plan.bSwap || Plan.bFull))
	{
		for (const FAcLandscapeNote& Note : PassHornClose)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
				AddVoice(ETimbre::Horn, PassPitch(Note.Semitones, bDarkMode),
					0.050f * Level * PassMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.24f,
					-0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.055f);
				break;
			}
		}
	}

	// GiantHandDrum (omitted on heavy creatures) and FrameDrumSmall snow-pass stride.
	if (!bHeavy)
	{
		if (Unit == 0)
		{
			const FHumanTouch Hit = GetHumanTouch(9, 0.008f, 0.10f);
			AddVoice(ETimbre::GiantHandDrum, 0, 0.052f * Level * DrumScale * PassMakeup * Hit.Lift,
				bLastBar ? 0.70f : 0.50f, -0.08f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		else if (!bLastBar && StatementBar >= 4 && Unit == 5)
		{
			const FHumanTouch Hit = GetHumanTouch(10, 0.008f, 0.10f);
			AddVoice(ETimbre::GiantHandDrum, 0, 0.032f * Level * DrumScale * PassMakeup * Hit.Lift,
				0.42f, -0.06f, false, ELayer::Ambient, Hit.LateSeconds);
		}
	}
	if (!bLastBar)
	{
		float FrameWeight = 0.0f;
		if (Unit == 0) { FrameWeight = 0.82f; }
		else if (Unit == 3) { FrameWeight = 0.62f; }
		else if (Unit == 4) { FrameWeight = 0.72f; }
		else if (Unit == 6) { FrameWeight = 0.58f; }
		else if (Unit == 7 && StatementBar % 2 == 1 && !bDarkMode) { FrameWeight = 0.36f; }
		if (FrameWeight > 0.0f)
		{
			const FHumanTouch Hit = GetHumanTouch(11, 0.007f, 0.12f);
			AddVoice(ETimbre::FrameDrumSmall, 0, 0.024f * FrameWeight * Level * DrumScale * PassMakeup * Hit.Lift,
				0.30f, 0.18f, false, ELayer::Ambient, Hit.LateSeconds);
		}
	}
}
