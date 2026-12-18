#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Ancient's active labyrinth-expedition track, "Obsidian Steps": 6/8 at dotted-quarter = 86 in
// E Dorian (RootMidi = 52, a whole step above D), five twenty-four-bar statements (about 167 s)
// plus seven rest bars (about 10 s). Rolling ClassicalGuitar, antique DanTranh and PizzicatoCello
// interlock over ContrabassPizzicato, warm FrameDrumSmall and muted LogDrum, with expressive
// Violin and woody Oboe trading an agile ancient theme. Under active threat (bThreatened) E Dorian
// shifts to clean E-minor/open-fifth dark voicings (avoiding B-F tritones), the triple-plucked
// ostinato thins to strong dotted-quarter beats (resting DanTranh so combat drives stay clear),
// lead drops off-beat pickups and ducks to 48%, low bass ducks to 50%, ambient drums drop to 30%
// on strong beats, and heavy creatures clear ContrabassPizzicato and LogDrum.

namespace
{
	struct FAcObsidianChord
	{
		int32 Bass;
		int32 Guitar[4];
		int32 Dan[4];
		int32 Pizz[3];
	};

	struct FAcObsidianStatement
	{
		// Guitar, dan tranh, pizzicato cello and drums drive Parts A and B; Violin enters on A'.
		bool bInterlude;
		// Swap Part A and Part B between Violin and Oboe.
		bool bSwap;
		// Full labyrinth crest: Oboe lower harmony joins Violin on Part A' (zero unison).
		bool bFull;
		float Energy;
	};
}

// Agile E Dorian chords relative to E3 (MIDI 52): Em, D, A, Bm, G.
static constexpr FAcObsidianChord ObsidianChords[] =
{
	{-12, {-12, -5, 0, 3}, {0, 3, 7, 12}, {-12, -5, 0}},      // Em
	{-14, {-7, -2, 2, 5}, {-2, 2, 5, 10}, {-14, -7, -2}},     // D
	{-19, {-7, -3, 0, 5}, {-3, 0, 5, 9}, {-7, 0, 5}},         // A
	{-17, {-5, 2, 7, 10}, {-2, 2, 7, 10}, {-10, -5, -2}},     // Bm
	{-21, {-9, -5, -2, 3}, {-2, 3, 7, 10}, {-9, -2, 3}}       // G
};

// Clean E-minor/open-fifth combat voicings (zero B-F tritones or low C-vs-B rubs).
static constexpr FAcObsidianChord ObsidianDarkChords[] =
{
	{-12, {-12, -5, 0, 3}, {0, 3, 7, 12}, {-12, -5, 0}},      // Em
	{-14, {-7, -2, 5, 10}, {-2, 5, 10, 12}, {-14, -7, -2}},   // D5/open
	{-19, {-7, -4, 0, 5}, {-4, 0, 5, 8}, {-7, 0, 5}},         // Am
	{-12, {-5, 0, 7, 12}, {-5, 0, 7, 12}, {-5, 0, 7}},        // Em/B open (replaces B-F tritone)
	{-21, {-9, -5, -2, 3}, {-2, 3, 7, 10}, {-9, -2, 3}}       // G
};
enum : int32 { ObsEm, ObsD, ObsA, ObsBm, ObsG };

static constexpr int32 ObsidianHarmony[24] =
{
	ObsEm, ObsEm, ObsD, ObsD, ObsA, ObsD, ObsBm, ObsEm,
	ObsG, ObsG, ObsD, ObsD, ObsA, ObsBm, ObsD, ObsEm,
	ObsEm, ObsD, ObsA, ObsEm, ObsG, ObsD, ObsBm, ObsEm
};

// Expressive Violin Part A melody (bars 0-7, steps 0..47), relative to E3 (52) (MIDI 61..71, fits Oboe too).
static constexpr FAcLandscapeNote ObsidianPartA[] =
{
	{0, 12, 3}, {3, 15, 2}, {5, 17, 1},
	{6, 19, 3}, {9, 15, 3},
	{12, 14, 3}, {15, 17, 2}, {17, 14, 1},
	{18, 10, 3}, {21, 12, 3},
	{24, 9, 3}, {27, 12, 2}, {29, 17, 1},
	{30, 14, 3}, {33, 10, 3},
	{36, 10, 3}, {39, 14, 3},
	{42, 12, 5}
};

// Woody Oboe Part B answer (bars 8-15, steps 48..95), relative to E3 (52) (MIDI 59..67, fits Violin too).
static constexpr FAcLandscapeNote ObsidianPartB[] =
{
	{48, 10, 3}, {51, 15, 2}, {53, 14, 1},
	{54, 10, 3}, {57, 7, 3},
	{60, 10, 3}, {63, 14, 2}, {65, 12, 1},
	{66, 10, 5},
	{72, 9, 3}, {75, 12, 2}, {77, 9, 1},
	{78, 7, 3}, {81, 10, 3},
	{84, 14, 3}, {87, 10, 3},
	{90, 12, 5}
};

// Soaring Violin Part A' return (bars 16-23, steps 96..143), relative to E3 (52) (MIDI 62..74).
static constexpr FAcLandscapeNote ObsidianPartAPrime[] =
{
	{96, 19, 3}, {99, 22, 2}, {101, 19, 1},
	{102, 17, 3}, {105, 14, 3},
	{108, 17, 3}, {111, 21, 2}, {113, 19, 1},
	{114, 15, 3}, {117, 12, 3},
	{120, 15, 3}, {123, 19, 2}, {125, 17, 1},
	{126, 14, 3}, {129, 10, 3},
	{132, 14, 3}, {135, 19, 3},
	{138, 12, 6}
};

// Lower Oboe harmony under Violin on Part A' in full statements (MIDI 59..67, zero unison).
static constexpr FAcLandscapeNote ObsidianOboeHarmony[] =
{
	{96, 12, 3}, {99, 15, 3},
	{102, 10, 3}, {105, 10, 3},
	{108, 12, 3}, {111, 9, 3},
	{114, 12, 3}, {117, 7, 3},
	{120, 10, 3}, {123, 15, 3},
	{126, 10, 3}, {129, 7, 3},
	{132, 10, 3}, {135, 14, 3},
	{138, 7, 6}
};

// Five twenty-four-bar statements (about 167 s) plus seven rest bars (about 10 s).
static constexpr FAcObsidianStatement ObsidianPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.95f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f},
	{false, true, true, 0.88f}
};
static_assert(UE_ARRAY_COUNT(ObsidianPlan) == AcAncientObsidianStepsTrack.Statements);

static constexpr float ObsidianUnitDb[6] = {0.0f, -2.7f, -1.6f, -0.9f, -2.8f, -1.5f};
static constexpr float ObsidianPhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.4f};
static constexpr float ObsidianClosingFade[6] = {0.88f, 0.78f, 0.68f, 0.58f, 0.50f, 0.42f};

static int32 ObsidianPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat lower C# -> C (pc 9 -> 8) and lift F# -> G (pc 2 -> 3) so zero
	// F-vs-B tritones clash with combat drives/stingers in E minor.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	return Semitones - (PitchClass == 9 ? 1 : 0);
}

void FAcMusicRenderer::AddAncientObsidianSteps(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcAncientObsidianStepsTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcObsidianStatement& Plan = ObsidianPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 23;
	const float Fade = Position.bClosing && StatementBar >= 18 ? ObsidianClosingFade[StatementBar - 18] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (ObsidianUnitDb[Unit] + ObsidianPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bThreatened ? 0.30f : 1.0f;
	constexpr float ObsidianMakeup = 1.13f;

	const int32 ChordIdx = ObsidianHarmony[StatementBar];
	const FAcObsidianChord& Chord = bThreatened ? ObsidianDarkChords[ChordIdx] : ObsidianChords[ChordIdx];

	// ContrabassPizzicato pulse (yields to heavy creatures; downbeat-only at 50% in combat).
	if (!bHeavy && (Unit == 0 || (!bThreatened && !bLastBar && Unit == 3)))
	{
		const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.08f);
		const float BassScale = bThreatened ? 0.50f : 1.0f;
		AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
			0.038f * (Unit == 0 ? 1.0f : 0.72f) * Level * BassScale * ObsidianMakeup * Touch.Lift,
			2.6f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Rolling ClassicalGuitar, antique DanTranh and PizzicatoCello interlock. Under threat
	// thin to strong dotted-quarter beats and rest DanTranh so combat drives stay clear.
	if (bThreatened)
	{
		if (Unit == 0 || Unit == 3)
		{
			const int32 GIdx = Unit == 0 ? 0 : 2;
			const FHumanTouch Touch = GetHumanTouch(2, 0.007f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[GIdx],
				0.036f * (Unit == 0 ? 0.92f : 0.78f) * Level * ObsidianMakeup * Touch.Lift,
				2.6f * EighthSeconds(), -0.20f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (Unit == 0)
		{
			const FHumanTouch PTouch = GetHumanTouch(3, 0.008f, 0.08f);
			AddVoice(ETimbre::PizzicatoCello, Chord.Pizz[0],
				0.018f * Level * ObsidianMakeup * PTouch.Lift,
				2.4f * EighthSeconds(), 0.14f, true, ELayer::Ambient, PTouch.LateSeconds);
		}
	}
	else if (!bLastBar)
	{
		if (Unit == 0 || Unit == 2 || Unit == 3 || Unit == 5)
		{
			const int32 GIdx = Unit == 0 ? 0 : Unit == 2 ? 1 : Unit == 3 ? 2 : 3;
			const float GW = Unit == 0 ? 0.95f : Unit == 3 ? 0.84f : Unit == 2 ? 0.74f : 0.72f;
			const FHumanTouch Touch = GetHumanTouch(2, 0.007f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[GIdx],
				0.040f * GW * Level * ObsidianMakeup * Touch.Lift,
				2.4f * EighthSeconds(), -0.20f, true, ELayer::Ambient, Touch.LateSeconds);

			const int32 PIdx = Unit == 0 ? 0 : Unit == 3 ? 2 : 1;
			const float PW = Unit == 0 ? 0.86f : Unit == 3 ? 0.80f : Unit == 2 ? 0.70f : 0.64f;
			const FHumanTouch PTouch = GetHumanTouch(3, 0.008f, 0.08f);
			AddVoice(ETimbre::PizzicatoCello, Chord.Pizz[PIdx],
				0.032f * PW * Level * ObsidianMakeup * PTouch.Lift,
				2.2f * EighthSeconds(), 0.14f, true, ELayer::Ambient, PTouch.LateSeconds);
		}
		if (Unit != 2)
		{
			const int32 DIdx = Unit == 0 ? 0 : Unit == 1 ? 1 : Unit == 3 ? 2 : Unit == 4 ? 3 : 1;
			const float DW = Unit == 0 ? 0.86f : Unit == 3 ? 0.80f : Unit == 4 ? 0.68f : Unit == 1 ? 0.64f : 0.56f;
			const FHumanTouch Touch = GetHumanTouch(4, 0.007f, 0.08f);
			AddVoice(ETimbre::DanTranh, Chord.Dan[DIdx],
				0.028f * DW * Level * ObsidianMakeup * Touch.Lift,
				2.0f * EighthSeconds(), 0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::ClassicalGuitar, -12, 0.040f * Plan.Energy * Fade * ObsidianMakeup,
			5.0f * EighthSeconds(), -0.20f, true, ELayer::Ambient);
		AddVoice(ETimbre::DanTranh, 12, 0.028f * Plan.Energy * Fade * ObsidianMakeup,
			5.0f * EighthSeconds(), 0.22f, true, ELayer::Ambient);
		AddVoice(ETimbre::PizzicatoCello, 0, 0.032f * Plan.Energy * Fade * ObsidianMakeup,
			5.0f * EighthSeconds(), 0.14f, true, ELayer::Ambient);
	}

	// Expressive Violin and woody Oboe trading Parts A and B (resting in interlude A and B).
	// Under threat drop off-beat 1-eighth pickups (Unit == 5) and duck to 48% so the melody
	// stays locked to the 6/8 pulse alongside combat drives.
	const float LeadScale = bThreatened ? 0.48f : 1.0f;
	if (!Plan.bInterlude && (!bThreatened || Unit != 5))
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::Oboe : ETimbre::Violin;
		const ETimbre LeadB = Plan.bSwap ? ETimbre::Violin : ETimbre::Oboe;
		for (const FAcLandscapeNote& Note : ObsidianPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.06f);
				AddVoice(LeadA, ObsidianPitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.046f : 0.054f) * Level * LeadScale * ObsidianMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.22f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.045f);
				break;
			}
		}
		for (const FAcLandscapeNote& Note : ObsidianPartB)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.06f);
				AddVoice(LeadB, ObsidianPitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.054f : 0.046f) * Level * LeadScale * ObsidianMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.22f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.045f);
				break;
			}
		}
	}

	// Soaring Violin Part A' return (with lower Oboe harmony in full statements).
	if (!bThreatened || Unit != 5)
	{
		for (const FAcLandscapeNote& Note : ObsidianPartAPrime)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.008f, 0.06f);
				AddVoice(ETimbre::Violin, ObsidianPitch(Note.Semitones, bThreatened),
					(Plan.bInterlude ? 0.048f : 0.056f) * Level * LeadScale * ObsidianMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.24f, -0.10f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.045f);
				break;
			}
		}
	}
	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : ObsidianOboeHarmony)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.010f, 0.06f);
				AddVoice(ETimbre::Oboe, ObsidianPitch(Note.Semitones, bThreatened),
					0.034f * Level * LeadScale * ObsidianMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.22f, 0.18f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.045f);
				break;
			}
		}
	}

	// Warm FrameDrumSmall and muted LogDrum labyrinth pulse (strong beats only under threat).
	if (!bLastBar)
	{
		if (Unit == 0 || Unit == 3 || (!bThreatened && Unit == 2))
		{
			const float W = Unit == 0 ? 0.84f : Unit == 3 ? 0.70f : 0.54f;
			const FHumanTouch Touch = GetHumanTouch(10, 0.008f, 0.08f);
			AddVoice(ETimbre::FrameDrumSmall, 0,
				0.022f * W * Level * DrumScale * ObsidianMakeup * Touch.Lift,
				0.42f, 0.14f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!bHeavy && (Unit == 0 || Unit == 3 || (!bThreatened && Unit == 5)))
		{
			const float W = Unit == 0 ? 0.82f : Unit == 3 ? 0.66f : 0.48f;
			const FHumanTouch Touch = GetHumanTouch(11, 0.008f, 0.08f);
			AddVoice(ETimbre::LogDrum, 0,
				0.024f * W * Level * DrumScale * ObsidianMakeup * Touch.Lift,
				0.40f, -0.12f, false, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 && !bHeavy)
	{
		AddVoice(ETimbre::LogDrum, 0,
			0.024f * 0.86f * Plan.Energy * Fade * DrumScale * ObsidianMakeup,
			0.48f, -0.12f, false, ELayer::Ambient);
	}
}
