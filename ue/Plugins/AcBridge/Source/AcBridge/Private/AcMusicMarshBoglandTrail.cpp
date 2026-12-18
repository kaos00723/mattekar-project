#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Marsh's lively wetland causeway track, "Bogland Trail": 6/8 at dotted-quarter = 94 in
// G Mixolydian (RootMidi = 55, a fourth above D), six twenty-four-bar statements (about 184 s)
// plus eight rest bars (about 10 s). Rolling ClassicalGuitar, Strumstick and ConcertHarp over
// ContrabassPizzicato, warm CongaOpen, FrameDrumSmall and light Shaker, with soaring Violin and
// clear AltoRecorder trading an adventurous trail tune. Under threat (bDarkMode) G Mixolydian
// shifts to clean G-minor/open-fifth dark voicings (avoiding D-Ab tritones), low bass ducks to
// 60%, ambient drums drop to 40%, and heavy creatures omit ContrabassPizzicato and CongaOpen.

namespace
{
	struct FAcBoglandChord
	{
		int32 Bass;
		int32 Guitar[4];
		int32 Strum[4];
		int32 Harp[3];
	};

	struct FAcBoglandStatement
	{
		// Guitar, strumstick, harp and light drums drive Parts A and B alone; Violin enters on A'.
		bool bInterlude;
		// Swap Part A and Part B between Violin and AltoRecorder.
		bool bSwap;
		// Full causeway crest: AltoRecorder lower harmony joins Violin on Part A'.
		bool bFull;
		float Energy;
	};
}

// Breezy G Mixolydian chords relative to G3 (MIDI 55): G, F, C, D.
static constexpr FAcBoglandChord BoglandChords[] =
{
	{-12, {-12, -5, 0, 4}, {0, 7, 12, 16}, {0, 7, 12}},      // G
	{-14, {-14, -7, -2, 2}, {-2, 5, 10, 14}, {-2, 5, 10}},   // F
	{-19, {-7, 0, 5, 9}, {-3, 0, 5, 12}, {-7, 0, 5}},        // C
	{-17, {-5, 2, 7, 11}, {-5, 2, 7, 14}, {-5, 2, 7}}        // D
};

// Clean G-minor/open-fifth combat voicings (zero D-Ab tritones or low Eb-vs-D rubs).
static constexpr FAcBoglandChord BoglandDarkChords[] =
{
	{-12, {-12, -5, 0, 3}, {0, 7, 12, 15}, {0, 7, 12}},      // Gm
	{-14, {-14, -7, -2, 5}, {-2, 5, 10, 12}, {-2, 5, 10}},   // F5/open
	{-19, {-7, 0, 5, 8}, {0, 5, 8, 12}, {-7, 0, 5}},         // Cm
	{-12, {-5, 0, 7, 12}, {-5, 0, 7, 12}, {-5, 0, 7}}        // Gm/D open (replaces D-Ab tritone)
};
enum : int32 { BoglandG, BoglandF, BoglandC, BoglandD };

static constexpr int32 BoglandHarmony[24] =
{
	BoglandG, BoglandG, BoglandF, BoglandF, BoglandC, BoglandF, BoglandD, BoglandG,
	BoglandC, BoglandC, BoglandG, BoglandG, BoglandF, BoglandC, BoglandD, BoglandG,
	BoglandG, BoglandF, BoglandC, BoglandG, BoglandF, BoglandC, BoglandD, BoglandG
};

// Soaring Violin Part A melody (bars 0-7, steps 0..47), relative to G3 (55) (MIDI 65..74, fits AltoRecorder too).
static constexpr FAcLandscapeNote BoglandPartA[] =
{
	{0, 12, 3}, {3, 16, 2}, {5, 19, 1},
	{6, 19, 3}, {9, 16, 3},
	{12, 17, 3}, {15, 19, 2}, {17, 17, 1},
	{18, 14, 3}, {21, 10, 3},
	{24, 12, 3}, {27, 17, 2}, {29, 16, 1},
	{30, 14, 3}, {33, 10, 3},
	{36, 14, 3}, {39, 19, 3},
	{42, 12, 5}
};

// Clear AltoRecorder Part B answer (bars 8-15, steps 48..95), relative to G3 (55) (MIDI 67..76, fits Violin too).
static constexpr FAcLandscapeNote BoglandPartB[] =
{
	{48, 17, 3}, {51, 21, 2}, {53, 19, 1},
	{54, 17, 3}, {57, 12, 3},
	{60, 16, 3}, {63, 19, 2}, {65, 16, 1},
	{66, 12, 5},
	{72, 14, 3}, {75, 17, 2}, {77, 14, 1},
	{78, 12, 3}, {81, 17, 3},
	{84, 19, 3}, {87, 14, 3},
	{90, 12, 5}
};

// Triumphant Violin Part A' return (bars 16-23, steps 96..143), relative to G3 (55) (MIDI 67..79).
static constexpr FAcLandscapeNote BoglandPartAPrime[] =
{
	{96, 19, 3}, {99, 24, 2}, {101, 21, 1},
	{102, 19, 3}, {105, 17, 3},
	{108, 21, 3}, {111, 19, 2}, {113, 17, 1},
	{114, 19, 3}, {117, 16, 3},
	{120, 17, 3}, {123, 19, 2}, {125, 21, 1},
	{126, 17, 3}, {129, 12, 3},
	{132, 14, 3}, {135, 19, 3},
	{138, 24, 6}
};

// AltoRecorder lower harmony under Violin on Part A' in full statements (MIDI 65..74, zero unison).
static constexpr FAcLandscapeNote BoglandAltoHarmony[] =
{
	{96, 12, 3}, {99, 16, 3},
	{102, 14, 3}, {105, 10, 3},
	{108, 17, 3}, {111, 12, 3},
	{114, 12, 3}, {117, 12, 3},
	{120, 10, 3}, {123, 14, 3},
	{126, 12, 3}, {129, 10, 3},
	{132, 10, 3}, {135, 14, 3},
	{138, 19, 6}
};

// Six twenty-four-bar statements (about 184 s) plus eight rest bars (about 10 s).
static constexpr FAcBoglandStatement BoglandPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.95f},
	{true, false, false, 0.78f},
	{false, false, true, 0.98f},
	{false, true, true, 1.00f},
	{false, false, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(BoglandPlan) == AcMarshBoglandTrailTrack.Statements);

static constexpr float BoglandUnitDb[6] = {0.0f, -2.7f, -1.7f, -0.9f, -2.8f, -1.6f};
static constexpr float BoglandPhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.4f};
static constexpr float BoglandClosingFade[6] = {0.88f, 0.78f, 0.68f, 0.58f, 0.50f, 0.42f};

static int32 BoglandPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under threat B -> Bb (pc 4 -> 3), E -> Eb (pc 9 -> 8), and A lifts to Bb (pc 2 -> 3)
	// so zero Ab-vs-D tritones clash with combat drives/stingers in G minor.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	const bool bLower = PitchClass == 4 || PitchClass == 9;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddMarshBoglandTrail(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcMarshBoglandTrailTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcBoglandStatement& Plan = BoglandPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 23;
	const float Fade = Position.bClosing && StatementBar >= 18 ? BoglandClosingFade[StatementBar - 18] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (BoglandUnitDb[Unit] + BoglandPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float BoglandMakeup = 1.03f;

	const int32 ChordIdx = BoglandHarmony[StatementBar];
	const FAcBoglandChord& Chord = bDarkMode ? BoglandDarkChords[ChordIdx] : BoglandChords[ChordIdx];

	// ContrabassPizzicato pulse (yields to heavy creatures; ducks to 60% in combat).
	if (!bHeavy && (Unit == 0 || ((!bLastBar || bDarkMode) && Unit == 3)))
	{
		const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.08f);
		const float BassScale = bDarkMode ? 0.60f : 1.0f;
		AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
			0.040f * (Unit == 0 ? 1.0f : 0.72f) * Level * BassScale * BoglandMakeup * Touch.Lift,
			2.5f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Rolling ClassicalGuitar, Strumstick and ConcertHarp causeway ostinato.
	if (!bLastBar || bDarkMode)
	{
		if (Unit == 0 || Unit == 2 || Unit == 3 || Unit == 5)
		{
			const int32 GIdx = Unit == 0 ? 0 : Unit == 2 ? 1 : Unit == 3 ? 2 : 3;
			const float GW = Unit == 0 ? 0.95f : Unit == 3 ? 0.84f : Unit == 2 ? 0.74f : 0.72f;
			const FHumanTouch Touch = GetHumanTouch(2, 0.007f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[GIdx],
				(bDarkMode ? 0.044f : 0.040f) * GW * Level * BoglandMakeup * Touch.Lift,
				2.2f * EighthSeconds(), -0.20f, true, ELayer::Ambient, Touch.LateSeconds);

			const int32 HIdx = Unit == 0 ? 0 : Unit == 3 ? 2 : 1;
			const float HW = Unit == 0 ? 0.86f : Unit == 3 ? 0.80f : Unit == 2 ? 0.70f : 0.66f;
			const FHumanTouch HTouch = GetHumanTouch(3, 0.008f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[HIdx],
				0.032f * HW * Level * BoglandMakeup * HTouch.Lift,
				2.2f * EighthSeconds(), 0.16f, true, ELayer::Ambient, HTouch.LateSeconds);
		}
		if (Unit != 2)
		{
			const int32 SIdx = Unit == 0 ? 0 : Unit == 1 ? 1 : Unit == 3 ? 2 : Unit == 4 ? 3 : 1;
			const float SW = Unit == 0 ? 0.88f : Unit == 3 ? 0.82f : Unit == 4 ? 0.68f : Unit == 1 ? 0.64f : 0.56f;
			const FHumanTouch Touch = GetHumanTouch(4, 0.007f, 0.08f);
			AddVoice(ETimbre::Strumstick, Chord.Strum[SIdx],
				0.030f * SW * Level * BoglandMakeup * Touch.Lift,
				1.8f * EighthSeconds(), 0.24f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::ClassicalGuitar, -12, 0.042f * Plan.Energy * Fade * BoglandMakeup,
			5.0f * EighthSeconds(), -0.20f, true, ELayer::Ambient);
		AddVoice(ETimbre::Strumstick, 12, 0.032f * Plan.Energy * Fade * BoglandMakeup,
			5.0f * EighthSeconds(), 0.24f, true, ELayer::Ambient);
		AddVoice(ETimbre::ConcertHarp, 12, 0.034f * Plan.Energy * Fade * BoglandMakeup,
			5.0f * EighthSeconds(), 0.16f, true, ELayer::Ambient);
	}

	// Violin and AltoRecorder trading Parts A and B (resting in interlude A and B).
	const float LeadScale = bDarkMode ? 0.90f : 1.0f;
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::AltoRecorder : ETimbre::Violin;
		const ETimbre LeadB = Plan.bSwap ? ETimbre::Violin : ETimbre::AltoRecorder;
		for (const FAcLandscapeNote& Note : BoglandPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.06f);
				AddVoice(LeadA, BoglandPitch(Note.Semitones, bDarkMode),
					(Plan.bSwap ? 0.046f : 0.056f) * Level * LeadScale * BoglandMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, Plan.bSwap ? 0.040f : 0.045f);
				break;
			}
		}
		for (const FAcLandscapeNote& Note : BoglandPartB)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.06f);
				AddVoice(LeadB, BoglandPitch(Note.Semitones, bDarkMode),
					(Plan.bSwap ? 0.056f : 0.046f) * Level * LeadScale * BoglandMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, 0.16f, true, ELayer::Ambient,
					Touch.LateSeconds, Plan.bSwap ? 0.045f : 0.040f);
				break;
			}
		}
	}

	// Triumphant Violin Part A' return (with AltoRecorder lower harmony in full statements).
	for (const FAcLandscapeNote& Note : BoglandPartAPrime)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.008f, 0.06f);
			AddVoice(ETimbre::Violin, BoglandPitch(Note.Semitones, bDarkMode),
				(Plan.bInterlude ? 0.048f : 0.058f) * Level * LeadScale * BoglandMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.22f, -0.10f, true, ELayer::Ambient,
				Touch.LateSeconds, 0.045f);
			break;
		}
	}
	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : BoglandAltoHarmony)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.010f, 0.06f);
				AddVoice(ETimbre::AltoRecorder, BoglandPitch(Note.Semitones, bDarkMode),
					0.036f * Level * LeadScale * BoglandMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, 0.18f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.040f);
				break;
			}
		}
	}

	// Warm CongaOpen, FrameDrumSmall and light Shaker percussion.
	if (!bLastBar)
	{
		if (!bHeavy && (Unit == 0 || Unit == 3 || Unit == 5))
		{
			const float W = Unit == 0 ? 0.90f : Unit == 3 ? 0.74f : 0.56f;
			const FHumanTouch Touch = GetHumanTouch(10, 0.008f, 0.08f);
			AddVoice(ETimbre::CongaOpen, 0,
				0.028f * W * Level * DrumScale * BoglandMakeup * Touch.Lift, 0.40f,
				-0.10f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (Unit == 0 || Unit == 2 || Unit == 3)
		{
			const float W = Unit == 0 ? 0.78f : Unit == 3 ? 0.66f : 0.52f;
			const FHumanTouch Touch = GetHumanTouch(11, 0.008f, 0.08f);
			AddVoice(ETimbre::FrameDrumSmall, 0,
				0.022f * W * Level * DrumScale * BoglandMakeup * Touch.Lift, 0.40f,
				0.14f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!Plan.bInterlude && (Unit == 1 || Unit == 4))
		{
			const FHumanTouch Touch = GetHumanTouch(12, 0.006f, 0.08f);
			AddVoice(ETimbre::Shaker, 0,
				0.009f * (Unit == 1 ? 0.44f : 0.46f) * Level * DrumScale * BoglandMakeup * Touch.Lift,
				0.14f, 0.30f, false, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 && !bHeavy)
	{
		AddVoice(ETimbre::CongaOpen, 0, 0.028f * 0.92f * Plan.Energy * Fade * DrumScale * BoglandMakeup,
			0.45f, -0.10f, false, ELayer::Ambient);
	}
}
