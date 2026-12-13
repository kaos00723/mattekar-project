#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Desert's steady sunlit trek track, "Caravan Horizon": 4/4 at quarter = 94 in D Aeolian
// (RootMidi = 50), four sixteen-bar statements (about 163 s) plus four rest bars (about 10 s).
// Warm, forward-moving desert journey without Hijaz cliches: reedy Oboe and expressive Violin
// trading horizon themes over a rolling Oud and FolkHarpLow ostinato, Bowed cello counter-swells,
// leather GiantHandDrum and FrameDrumSmall caravan gait, and dry Cabasa sand-step brush. Under
// threat E lowers to Eb (D Phrygian), ambient percussion steps back, and heavy creatures drop
// FolkHarpLow and GiantHandDrum.

namespace
{
	struct FAcCaravanChord
	{
		int32 Oud[4];
		int32 FolkHarp;
		int32 Bowed;
	};

	struct FAcCaravanStatement
	{
		// Oud, FolkHarpLow and FrameDrumSmall carry Part A quietly; Bowed cello sings Part B.
		bool bInterlude;
		// Swap Part A and Part B leads between Oboe and Violin.
		bool bSwap;
		// Fuller climax statement with Cabasa throughout and Oboe/Violin reunion on Part B cadence.
		bool bFull;
		float Energy;
	};
}

// D Aeolian chords relative to D3 (MIDI 50): Oud stays strictly in recorded roots {43..50} (-7..0).
static constexpr FAcCaravanChord CaravanChords[] =
{
	{{0, -5, 0, -2}, -12, 0},    // Dm: oud D3/A2/D3/C3, folk harp D2, bowed D3
	{{-2, -7, -2, -5}, -2, 10},  // C: oud C3/G2/C3/A2, folk harp C3, bowed C4
	{{-4, -5, -4, 0}, -4, 8},    // Bb: oud Bb2/A2/Bb2/D3, folk harp Bb2, bowed Bb3
	{{-5, -7, -5, -2}, -5, 7},   // Am: oud A2/G2/A2/C3, folk harp A2, bowed A3
	{{-7, 0, -4, -5}, -7, 5},    // Gm: oud G2/D3/Bb2/A2, folk harp G2, bowed G3
	{{-5, -2, -5, -7}, -9, 3},   // F: oud A2/C3/A2/G2, folk harp F2, bowed F3
	{{0, -5, -2, -5}, -12, 12}   // DmHigh: oud D3/A2/C3/A2, folk harp D2, bowed D4
};
enum : int32 { CaravanDm, CaravanC, CaravanBb, CaravanAm, CaravanGm, CaravanF, CaravanDmHigh };

static constexpr int32 CaravanHarmony[16] =
{
	CaravanDm, CaravanC, CaravanBb, CaravanAm, CaravanGm, CaravanF, CaravanC, CaravanDm,
	CaravanBb, CaravanC, CaravanDmHigh, CaravanDmHigh, CaravanGm, CaravanC, CaravanBb, CaravanDm
};

// Part A reedy desert-trek melody (bars 0-7, steps 0..63), relative to D3 (50).
static constexpr FAcLandscapeNote CaravanPartA[] =
{
	{0, 12, 3}, {3, 15, 2}, {5, 19, 3},
	{8, 17, 4}, {12, 15, 2}, {14, 14, 2},
	{16, 15, 3}, {19, 12, 2}, {21, 19, 3},
	{24, 17, 2}, {26, 15, 2}, {28, 14, 4},
	{32, 17, 3}, {35, 20, 2}, {37, 19, 3},
	{40, 15, 3}, {43, 17, 2}, {45, 19, 3},
	{48, 22, 3}, {51, 20, 2}, {53, 19, 2}, {55, 17, 1},
	{56, 12, 6}
};

// Part B sweeping horizon melody (bars 8-15, steps 64..127), relative to D3 (50).
static constexpr FAcLandscapeNote CaravanPartB[] =
{
	{64, 20, 3}, {67, 22, 2}, {69, 24, 3},
	{72, 22, 2}, {74, 20, 2}, {76, 19, 4},
	{80, 24, 3}, {83, 27, 2}, {85, 26, 3},
	{88, 24, 4}, {92, 22, 2}, {94, 20, 2},
	{96, 20, 3}, {99, 19, 2}, {101, 17, 3},
	{104, 22, 3}, {107, 24, 2}, {109, 26, 3},
	{112, 24, 3}, {115, 22, 2}, {117, 20, 2}, {119, 19, 1},
	{120, 24, 8}
};

// Lower Oboe counter-cadence reuniting with Violin on bars 14-15 (steps 112..127).
static constexpr FAcLandscapeNote CaravanClosingOboe[] =
{
	{112, 20, 3}, {115, 19, 2}, {117, 17, 3},
	{120, 12, 8}
};

// Warm Bowed cello melody for the interlude's Part B (bars 8-15, an octave below Part B).
static constexpr FAcLandscapeNote CaravanInterludeCello[] =
{
	{64, 8, 3}, {67, 10, 2}, {69, 12, 3},
	{72, 10, 2}, {74, 8, 2}, {76, 7, 4},
	{80, 12, 4}, {84, 10, 4},
	{88, 7, 6},
	{96, 5, 3}, {99, 7, 2}, {101, 8, 3},
	{104, 10, 4}, {108, 7, 4},
	{112, 8, 4}, {116, 7, 4},
	{120, 0, 8}
};

// Four sixteen-bar statements (about 163 s) plus four rest bars (about 10 s).
static constexpr FAcCaravanStatement CaravanPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, true, 0.98f},
	{true, false, false, 0.80f},
	{false, false, true, 0.94f}
};
static_assert(UE_ARRAY_COUNT(CaravanPlan) == AcDesertCaravanHorizonTrack.Statements);

static constexpr float CaravanUnitDb[8] = {0.0f, -2.6f, -1.6f, -2.2f, -0.8f, -2.5f, -1.4f, -2.4f};
static constexpr float CaravanPhraseDb[4] = {0.0f, -1.0f, -0.5f, -1.4f};
static constexpr float CaravanClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

static int32 CaravanPitch(int32 Semitones, bool bDark)
{
	// Under threat E lowers to Eb, turning D Aeolian into D Phrygian.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	return Semitones - (bDark && PitchClass == 2 ? 1 : 0);
}

void FAcMusicRenderer::AddDesertCaravanHorizon(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDesertCaravanHorizonTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcCaravanStatement& Plan = CaravanPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 15;
	const float Fade = Position.bClosing && StatementBar >= 12 ? CaravanClosingFade[StatementBar - 12] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (CaravanUnitDb[Unit] + CaravanPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 8.0f * EighthSeconds();
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float CaravanMakeup = 0.96f;

	const FAcCaravanChord& Chord = CaravanChords[CaravanHarmony[StatementBar]];

	// Rolling Oud desert caravan ostinato (units 0, 2, 3, 4, 6; settles on bar 15).
	// Under threat, lock the oud onto a taut D-Phrygian pedal (D-A / G-D) so it drives with the
	// danger layer and stinger instead of grinding C or Bb roots against D/Eb/A combat harmony.
	{
		static constexpr int32 DarkOudTonic[4] = {0, -5, 0, -5};
		static constexpr int32 DarkOudSub[4] = {-7, 0, -7, 0};
		const int32 ChordId = CaravanHarmony[StatementBar];
		const bool bSubBar = ChordId == CaravanGm || ChordId == CaravanBb || ChordId == CaravanF;
		const int32* OudTones = bDarkMode ? (bSubBar ? DarkOudSub : DarkOudTonic) : Chord.Oud;
		int32 OudIdx = -1;
		float Weight = 0.0f;
		if (!bLastBar)
		{
			if (Unit == 0) { OudIdx = 0; Weight = 1.00f; }
			else if (Unit == 2) { OudIdx = 1; Weight = 0.72f; }
			else if (Unit == 3) { OudIdx = 2; Weight = 0.85f; }
			else if (Unit == 4) { OudIdx = 0; Weight = 0.88f; }
			else if (Unit == 6) { OudIdx = 3; Weight = 0.75f; }
		}
		else if (Unit == 0 || Unit == 4)
		{
			OudIdx = Unit == 0 ? 0 : 1;
			Weight = Unit == 0 ? 1.00f : 0.70f;
		}
		if (OudIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.08f);
			AddVoice(ETimbre::Oud, CaravanPitch(OudTones[OudIdx], bDarkMode),
				0.044f * Weight * Level * CaravanMakeup * Touch.Lift, 2.2f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// FolkHarpLow deep desert drone roots (yields to heavy creatures and to the combat bass drive).
	if (!bHeavy && !bDarkMode && (Unit == 0 || (!bLastBar && Unit == 4)))
	{
		const FHumanTouch Touch = GetHumanTouch(2, 0.010f, 0.06f);
		AddVoice(ETimbre::FolkHarpLow, CaravanPitch(Chord.FolkHarp, bDarkMode),
			0.036f * (Unit == 0 ? 1.0f : 0.72f) * Level * CaravanMakeup * Touch.Lift,
			4.2f * EighthSeconds(), -0.10f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Warm Bowed cello counter-pad (bars 4-15) or interlude Part B solo cello melody.
	// Yields under threat so sustained C/Bb/F pads never clash with D/A stingers or the combat bass.
	if (Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : CaravanInterludeCello)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(3, 0.014f, 0.06f);
				AddVoice(ETimbre::Bowed, CaravanPitch(Note.Semitones, bDarkMode),
					0.046f * Level * CaravanMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.25f,
					0.12f, true, ELayer::Ambient, Touch.LateSeconds, 0.08f);
				break;
			}
		}
	}
	else if (!bDarkMode && Unit == 0 && StatementBar >= 4)
	{
		if (StatementBar != 11)
		{
			const int32 HoldBars = StatementBar == 10 ? 2 : 1;
			const FHumanTouch Touch = GetHumanTouch(3, 0.02f, 0.06f);
			const int32 PadPitch = StatementBar == 6 ? 5 : StatementBar == 7 ? 7 : Chord.Bowed;
			// 02-Bowed-60 (C4) sits ~4 dB hotter than the lower takes; trim upper pad tones gently.
			const float PadGain = PadPitch >= 10 ? 0.020f : 0.028f;
			AddVoice(ETimbre::Bowed, CaravanPitch(PadPitch, bDarkMode),
				PadGain * Plan.Energy * Fade * CaravanMakeup * Touch.Lift, HoldBars * BarSeconds + 0.25f,
				0.26f, true, ELayer::Ambient, Touch.LateSeconds, 0.22f);
		}
	}

	// Oboe and Violin trading Part A and Part B horizon themes (resting during interlude).
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::Violin : ETimbre::Oboe;
		const ETimbre LeadB = Plan.bSwap ? ETimbre::Oboe : ETimbre::Violin;
		for (const FAcLandscapeNote& Note : CaravanPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(5, 0.010f, 0.06f);
				const float Gain = LeadA == ETimbre::Oboe ? 0.058f : 0.064f;
				AddVoice(LeadA, CaravanPitch(Note.Semitones, bDarkMode),
					Gain * Level * CaravanMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.18f,
					-0.10f, true, ELayer::Ambient, Touch.LateSeconds, 0.045f);
				break;
			}
		}
		for (const FAcLandscapeNote& Note : CaravanPartB)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.06f);
				// Keep Oboe within its upper recorded reach when swapped onto Part B (down an octave on E5/F5).
				int32 Pitch = Note.Semitones;
				if (LeadB == ETimbre::Oboe && Pitch >= 26)
				{
					Pitch -= 12;
				}
				const float Gain = LeadB == ETimbre::Oboe ? 0.056f : 0.066f;
				AddVoice(LeadB, CaravanPitch(Pitch, bDarkMode),
					Gain * Level * CaravanMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.22f,
					0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.050f);
				break;
			}
		}
		// Oboe rejoins Violin on the closing cadence of bars 14-15.
		if (!Plan.bSwap || Plan.bFull)
		{
			for (const FAcLandscapeNote& Note : CaravanClosingOboe)
			{
				if (Note.Step == Step)
				{
					const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.06f);
					AddVoice(ETimbre::Oboe, CaravanPitch(Note.Semitones, bDarkMode),
						0.050f * Level * CaravanMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.22f,
						-0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.045f);
					break;
				}
			}
		}
	}

	// Leather caravan percussion: GiantHandDrum (omitted on heavy creatures) + FrameDrumSmall + Cabasa.
	if (!bHeavy)
	{
		if (Unit == 0)
		{
			const FHumanTouch Hit = GetHumanTouch(8, 0.008f, 0.10f);
			AddVoice(ETimbre::GiantHandDrum, 0, 0.048f * Level * DrumScale * CaravanMakeup * Hit.Lift,
				bLastBar ? 0.75f : 0.50f, -0.08f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		else if (!bLastBar && StatementBar >= 4 && Unit == 5)
		{
			const FHumanTouch Hit = GetHumanTouch(9, 0.008f, 0.10f);
			AddVoice(ETimbre::GiantHandDrum, 0, 0.030f * Level * DrumScale * CaravanMakeup * Hit.Lift,
				0.42f, -0.06f, false, ELayer::Ambient, Hit.LateSeconds);
		}
	}
	if (!bLastBar)
	{
		float FrameWeight = 0.0f;
		if (Unit == 0) { FrameWeight = 0.85f; }
		else if (Unit == 3) { FrameWeight = 0.65f; }
		else if (Unit == 4) { FrameWeight = 0.72f; }
		else if (Unit == 6) { FrameWeight = 0.60f; }
		else if (Unit == 7 && StatementBar % 2 == 1 && !bDarkMode) { FrameWeight = 0.38f; }
		if (FrameWeight > 0.0f)
		{
			const FHumanTouch Hit = GetHumanTouch(10, 0.007f, 0.12f);
			AddVoice(ETimbre::FrameDrumSmall, 0, 0.026f * FrameWeight * Level * DrumScale * CaravanMakeup * Hit.Lift,
				0.32f, 0.16f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		if ((StatementBar >= 4 || Plan.bFull) && (Unit == 2 || Unit == 6) && !Plan.bInterlude)
		{
			const FHumanTouch Brush = GetHumanTouch(11, 0.006f, 0.10f);
			AddVoice(ETimbre::Cabasa, 0, (Unit == 6 ? 0.024f : 0.018f) * Level * DrumScale * CaravanMakeup * Brush.Lift,
				0.22f, 0.30f, false, ELayer::Ambient, Brush.LateSeconds);
		}
	}

	// Meter-native Desert town proximity overlay: light darbuka accents near a city.
	const float Activity = GetTownTrackActivity();
	if (Activity >= 0.001f && !bLastBar && (!Position.bClosing || StatementBar < 14))
	{
		if (Unit == 0 || Unit == 3 || Unit == 6)
		{
			const float Accent = Unit == 0 ? 0.018f : 0.011f;
			AddVoice(ETimbre::Darbuka, Unit == 0 ? -18 : 0, Accent * Activity * Plan.Energy * CaravanMakeup,
				0.30f, 0.28f, false, ELayer::Ambient);
		}
	}
}
