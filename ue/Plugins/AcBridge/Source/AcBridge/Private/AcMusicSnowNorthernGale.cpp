#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Snow's brisk wind-whipped snowfields track, "Northern Gale": 6/8 at dotted-quarter = 98 in
// D Aeolian (RootMidi = 50), six twenty-four-bar statements (about 176 s) plus eight rest bars
// (about 10 s). Driving CelloSpiccatoSoft, ContrabassPizzicato and ConcertHarp ostinato under
// soaring Violin and reedy Oboe melodies, swirling ViolaSection swells, GiantHandDrum,
// FrameDrumSmall, muted RopeSnareOff, and alpine TubularBells2 crests. Under threat E lowers to
// Eb (D Phrygian) using clean open-fifth dark chord voicings that keep harp, viola and low string
// ostinatos cohesive alongside combat drives and stingers; low strings duck to 60%, ambient
// percussion drops to 40%, and heavy creatures omit ContrabassPizzicato, CelloSpiccatoSoft and
// GiantHandDrum.

namespace
{
	struct FAcGaleChord
	{
		int32 Bass;
		int32 Spiccato[2];
		int32 Harp[3];
		int32 Violas[2];
	};

	struct FAcGaleStatement
	{
		// Ostinato strings, harp and light drums drive Parts A and B alone; Violin drifts in on A'.
		bool bInterlude;
		// Swap Part A and Part B between Violin and Oboe.
		bool bSwap;
		// Full gale: Violin and Oboe soar together on A' with full snare and bells.
		bool bFull;
		float Energy;
	};
}

// D Aeolian chords relative to D3 (MIDI 50): Dm, DmHigh, C, CHigh, Bb, BbHigh, Am, Gm.
static constexpr FAcGaleChord GaleChords[] =
{
	{-12, {-12, -5}, {0, 7, 12}, {0, 7}},      // Dm
	{-12, {-12, 0}, {0, 7, 15}, {0, 7}},       // DmHigh
	{-14, {-14, -7}, {-2, 5, 10}, {-2, 5}},    // C
	{-14, {-14, -2}, {-2, 5, 14}, {-2, 5}},    // CHigh
	{-4, {-4, 0}, {-4, 3, 8}, {0, 8}},         // Bb
	{-4, {-4, -7}, {-4, 8, 12}, {0, 8}},       // BbHigh
	{-5, {-5, -2}, {-5, 2, 7}, {2, 7}},        // Am
	{-7, {-7, -4}, {-7, 0, 5}, {5, 8}}         // Gm
};
// Clean D-minor/open-fifth combat voicings (zero A-Eb tritone on Am, zero low Bb-vs-A rubs).
static constexpr FAcGaleChord GaleDarkChords[] =
{
	{-12, {-12, -5}, {0, 7, 12}, {0, 7}},      // Dm (open D-A)
	{-12, {-12, -5}, {0, 7, 15}, {0, 7}},      // DmHigh (D-A-F)
	{-12, {-12, -5}, {-2, 5, 10}, {0, 7}},     // C -> open C-G over D-A
	{-12, {-12, -5}, {-2, 5, 10}, {0, 7}},     // CHigh -> open C-G over D-A
	{-7, {-7, 0}, {-7, 0, 5}, {0, 5}},         // Bb -> open G-D
	{-7, {-7, 0}, {-7, 0, 5}, {0, 5}},         // BbHigh -> open G-D
	{-12, {-12, -5}, {-5, 0, 7}, {0, 7}},      // Am -> open A-D-A (no Eb tritone)
	{-7, {-7, 0}, {-7, 0, 5}, {0, 5}}          // Gm -> open G-D
};
enum : int32 { GaleDm, GaleDmHigh, GaleC, GaleCHigh, GaleBb, GaleBbHigh, GaleAm, GaleGm };

static constexpr int32 GaleHarmony[24] =
{
	GaleDm, GaleDmHigh, GaleC, GaleCHigh, GaleBb, GaleC, GaleAm, GaleDm,
	GaleBb, GaleBbHigh, GaleC, GaleCHigh, GaleGm, GaleAm, GaleBb, GaleC,
	GaleDm, GaleC, GaleBb, GaleAm, GaleGm, GaleC, GaleBb, GaleDm
};

// Soaring Violin Part A lead (bars 0-7, steps 0..47), relative to D3 (50).
static constexpr FAcLandscapeNote GalePartA[] =
{
	{0, 24, 3}, {3, 27, 2}, {5, 26, 1},
	{6, 24, 3}, {9, 19, 3},
	{12, 22, 3}, {15, 24, 2}, {17, 22, 1},
	{18, 19, 2}, {20, 17, 1}, {21, 19, 3},
	{24, 20, 3}, {27, 24, 2}, {29, 22, 1},
	{30, 26, 3}, {33, 22, 3},
	{36, 22, 2}, {38, 20, 1}, {39, 19, 3},
	{42, 24, 5}
};

// Reedy Oboe Part B answer (bars 8-15, steps 48..95), relative to D3 (50).
static constexpr FAcLandscapeNote GalePartB[] =
{
	{48, 20, 3}, {51, 24, 2}, {53, 22, 1},
	{54, 20, 3}, {57, 15, 3},
	{60, 17, 3}, {63, 22, 2}, {65, 20, 1},
	{66, 22, 5},
	{72, 20, 3}, {75, 17, 2}, {77, 15, 1},
	{78, 19, 3}, {81, 22, 3},
	{84, 24, 3}, {87, 20, 2}, {89, 19, 1},
	{90, 22, 5}
};

// Triumphant Part A' return (bars 16-23, steps 96..143), relative to D3 (50).
static constexpr FAcLandscapeNote GalePartAPrime[] =
{
	{96, 24, 3}, {99, 27, 2}, {101, 29, 1},
	{102, 26, 3}, {105, 22, 3},
	{108, 24, 3}, {111, 20, 2}, {113, 19, 1},
	{114, 22, 3}, {117, 19, 3},
	{120, 20, 3}, {123, 24, 2}, {125, 26, 1},
	{126, 29, 3}, {129, 26, 2}, {131, 22, 1},
	{132, 24, 2}, {134, 22, 1}, {135, 20, 2}, {137, 19, 1},
	{138, 24, 6}
};

// Oboe harmony counter-line on Part A' (full statements) and closing cadence (bars 22-23).
static constexpr FAcLandscapeNote GaleOboeFullAPrime[] =
{
	{96, 15, 3}, {99, 19, 3},
	{102, 17, 3}, {105, 15, 3},
	{108, 20, 3}, {111, 17, 3},
	{114, 19, 3}, {117, 15, 3},
	{120, 17, 3}, {123, 20, 3},
	{126, 22, 3}, {129, 19, 3},
	{132, 20, 3}, {135, 19, 3},
	{138, 12, 6}
};
static constexpr FAcLandscapeNote GaleOboeClose[] =
{
	{132, 20, 3}, {135, 19, 3},
	{138, 12, 6}
};

// Alpine TubularBells2 crest accents (native roots D5=24, A4=19).
static constexpr FAcLandscapeNote GaleBellNotes[] =
{
	{0, 24, 4}, {48, 19, 4}, {96, 24, 4}, {138, 24, 6}
};

// Six twenty-four-bar statements (about 176 s) plus eight rest bars (about 10 s).
static constexpr FAcGaleStatement GalePlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.96f},
	{true, false, false, 0.78f},
	{false, false, true, 0.98f},
	{false, true, true, 1.00f},
	{false, false, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(GalePlan) == AcSnowNorthernGaleTrack.Statements);

static constexpr float GaleUnitDb[6] = {0.0f, -2.8f, -1.8f, -0.9f, -2.8f, -1.6f};
static constexpr float GalePhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.4f};
static constexpr float GaleClosingFade[6] = {0.88f, 0.78f, 0.68f, 0.58f, 0.50f, 0.42f};

static int32 GalePitch(int32 Semitones, bool bDark)
{
	// Under threat E lowers to Eb, turning D Aeolian into D Phrygian.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	return Semitones - (bDark && PitchClass == 2 ? 1 : 0);
}

void FAcMusicRenderer::AddSnowNorthernGale(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcSnowNorthernGaleTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcGaleStatement& Plan = GalePlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 23;
	const float Fade = Position.bClosing && StatementBar >= 18 ? GaleClosingFade[StatementBar - 18] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (GaleUnitDb[Unit] + GalePhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 6.0f * EighthSeconds();
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float GaleMakeup = 0.92f;

	const FAcGaleChord& Chord = bDarkMode
		? GaleDarkChords[GaleHarmony[StatementBar]]
		: GaleChords[GaleHarmony[StatementBar]];

	// ContrabassPizzicato and CelloSpiccatoSoft ostinato (yield to heavy creatures; duck to 60% in combat).
	if (!bHeavy)
	{
		const float LowScale = bDarkMode ? 0.60f : 1.0f;
		if (Unit == 0 || (!bLastBar && Unit == 3))
		{
			const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.08f);
			AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
				0.040f * (Unit == 0 ? 1.0f : 0.72f) * Level * LowScale * GaleMakeup * Touch.Lift,
				2.5f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!bLastBar && (Unit == 0 || Unit == 2 || Unit == 3 || Unit == 5))
		{
			const int32 Tone = (Unit == 0 || Unit == 3) ? Chord.Spiccato[0] : Chord.Spiccato[1];
			const float Weight = Unit == 0 ? 1.00f : Unit == 3 ? 0.85f : Unit == 5 ? 0.70f : 0.65f;
			const FHumanTouch Touch = GetHumanTouch(2, 0.007f, 0.08f);
			AddVoice(ETimbre::CelloSpiccatoSoft, Tone,
				0.034f * Weight * Level * LowScale * GaleMakeup * Touch.Lift, 1.6f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// ConcertHarp brisk 6/8 ostinato.
	if (!bLastBar)
	{
		static constexpr int32 HarpOrder[6] = {0, 1, 2, 1, 0, 2};
		static constexpr float HarpWeights[6] = {0.95f, 0.68f, 0.82f, 0.85f, 0.65f, 0.78f};
		const FHumanTouch Touch = GetHumanTouch(3, 0.008f, 0.08f);
		AddVoice(ETimbre::ConcertHarp, Chord.Harp[HarpOrder[Unit]],
			0.034f * HarpWeights[Unit] * Level * GaleMakeup * Touch.Lift, 2.2f * EighthSeconds(),
			0.22f, true, ELayer::Ambient, Touch.LateSeconds);
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::ConcertHarp, 12, 0.038f * Plan.Energy * Fade * GaleMakeup,
			4.5f * EighthSeconds(), 0.22f, true, ELayer::Ambient);
	}

	// Swirling ViolaSection swells in Parts B and A' (open D-A/G-D fifths under threat).
	if (Unit == 0 && StatementBar >= 8)
	{
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(4 + Voice, 0.02f, 0.08f);
			AddVoice(ETimbre::ViolaSection, Chord.Violas[Voice],
				0.016f * Plan.Energy * Fade * GaleMakeup * Viola.Lift, BarSeconds + 0.25f,
				Voice == 0 ? -0.28f : 0.28f, true, ELayer::Ambient, Viola.LateSeconds, 0.20f);
		}
	}

	// Violin and Oboe trading Parts A and B (resting during interlude A and B).
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::Oboe : ETimbre::Violin;
		const ETimbre LeadB = Plan.bSwap ? ETimbre::Violin : ETimbre::Oboe;
		for (const FAcLandscapeNote& Note : GalePartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.06f);
				// Keep Oboe comfortably inside its recorded range when swapped onto Part A.
				const int32 Pitch = (LeadA == ETimbre::Oboe && Note.Semitones >= 26) ? Note.Semitones - 12 : Note.Semitones;
				AddVoice(LeadA, GalePitch(Pitch, bDarkMode),
					(LeadA == ETimbre::Violin ? 0.060f : 0.054f) * Level * GaleMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.16f, -0.10f, true, ELayer::Ambient, Touch.LateSeconds, 0.038f);
				break;
			}
		}
		for (const FAcLandscapeNote& Note : GalePartB)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.06f);
				AddVoice(LeadB, GalePitch(Note.Semitones, bDarkMode),
					(LeadB == ETimbre::Violin ? 0.060f : 0.054f) * Level * GaleMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.16f, 0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.040f);
				break;
			}
		}
	}

	// Triumphant Part A' return: Violin carries the theme; Oboe harmonizes on full/closing statements.
	for (const FAcLandscapeNote& Note : GalePartAPrime)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.008f, 0.06f);
			AddVoice(ETimbre::Violin, GalePitch(Note.Semitones, bDarkMode),
				(Plan.bInterlude ? 0.050f : 0.062f) * Level * GaleMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.18f, -0.10f, true, ELayer::Ambient, Touch.LateSeconds, 0.038f);
			break;
		}
	}
	if (!Plan.bInterlude)
	{
		const TConstArrayView<FAcLandscapeNote> OboeReturn = Plan.bFull
			? TConstArrayView<FAcLandscapeNote>(GaleOboeFullAPrime)
			: TConstArrayView<FAcLandscapeNote>(GaleOboeClose);
		for (const FAcLandscapeNote& Note : OboeReturn)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.008f, 0.06f);
				AddVoice(ETimbre::Oboe, GalePitch(Note.Semitones, bDarkMode),
					0.046f * Level * GaleMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.18f,
					0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.040f);
				break;
			}
		}
	}

	// Brisk snow-march percussion: GiantHandDrum (omitted on heavy), FrameDrumSmall, RopeSnareOff, TubularBells2.
	if (!bHeavy)
	{
		if (Unit == 0)
		{
			const FHumanTouch Hit = GetHumanTouch(10, 0.007f, 0.10f);
			AddVoice(ETimbre::GiantHandDrum, 0, 0.038f * Level * DrumScale * GaleMakeup * Hit.Lift,
				bLastBar ? 0.65f : 0.45f, -0.10f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		else if (!bLastBar && StatementBar >= 4 && StatementBar % 2 == 0 && Unit == 4)
		{
			const FHumanTouch Hit = GetHumanTouch(11, 0.007f, 0.10f);
			AddVoice(ETimbre::GiantHandDrum, 0, 0.022f * Level * DrumScale * GaleMakeup * Hit.Lift,
				0.35f, -0.08f, false, ELayer::Ambient, Hit.LateSeconds);
		}
	}
	if (!bLastBar && (Unit == 0 || Unit == 3 || Unit == 5))
	{
		const float Weight = Unit == 0 ? 0.82f : Unit == 3 ? 0.72f : 0.52f;
		const FHumanTouch Hit = GetHumanTouch(12, 0.006f, 0.12f);
		AddVoice(ETimbre::FrameDrumSmall, 0, 0.024f * Weight * Level * DrumScale * GaleMakeup * Hit.Lift,
			0.28f, 0.18f, false, ELayer::Ambient, Hit.LateSeconds);
	}
	if (!bLastBar && !Plan.bInterlude && (StatementBar >= 8 || Plan.bFull) && (Unit == 2 || Unit == 3 || Unit == 5))
	{
		const float Weight = Unit == 3 ? 0.68f : Unit == 2 ? 0.50f : 0.45f;
		const FHumanTouch Hit = GetHumanTouch(13, 0.006f, 0.10f);
		AddVoice(ETimbre::RopeSnareOff, 0, 0.016f * Weight * Level * DrumScale * GaleMakeup * Hit.Lift,
			0.20f, 0.26f, false, ELayer::Ambient, Hit.LateSeconds);
	}
	for (const FAcLandscapeNote& Note : GaleBellNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(14, 0.008f, 0.08f);
			AddVoice(ETimbre::TubularBells2, GalePitch(Note.Semitones, bDarkMode),
				0.016f * Plan.Energy * Fade * GaleMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.70f,
				-0.34f, true, ELayer::Ambient, Touch.LateSeconds);
			break;
		}
	}
}
