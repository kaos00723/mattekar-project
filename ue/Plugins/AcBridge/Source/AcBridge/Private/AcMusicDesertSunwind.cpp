#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Desert's brisk sunlit dune-ride track, "Sunwind": 6/8 at dotted-quarter = 100 in D Dorian
// (RootMidi = 50), seven twenty-two-bar statements (about 185 s) plus eight rest bars (about 10 s).
// Sweeping Violin and bright ConcertFlute trading open-dune melodies over crisp Strumstick
// (saz-like) and Oud ostinato, bouncy ContrabassPizzicato, lively Darbuka, CongaOpen, and
// Tambourine shimmer. Under threat E lowers to Eb and B lowers to Bb (D Phrygian), ambient
// percussion steps back, and heavy creatures drop ContrabassPizzicato and CongaOpen.

namespace
{
	struct FAcSunwindChord
	{
		int32 Bass;
		int32 Oud[2];
		int32 Strum[3];
	};

	struct FAcSunwindStatement
	{
		// Strumstick, Oud, ContrabassPizzicato and light Darbuka drive Part A and Part B alone; Violin returns on A'.
		bool bInterlude;
		// Swap Part A and Part B between Violin and ConcertFlute.
		bool bSwap;
		// Both Violin and ConcertFlute soar in harmony on Part A' with full percussion.
		bool bDuet;
		float Energy;
	};
}

// D Dorian chords relative to D3 (MIDI 50): Dm, DmHigh, C, CHigh, G, GHigh, Am.
// Oud stays strictly inside its recorded roots {43..50} (-7..0).
static constexpr FAcSunwindChord SunwindChords[] =
{
	{-12, {0, -5}, {7, 12, 15}},    // Dm: bass D2, oud D3/A2, strum A3-D4-F4
	{-12, {0, -5}, {7, 12, 19}},    // DmHigh: bass D2, oud D3/A2, strum A3-D4-A4
	{-14, {-2, -7}, {5, 10, 14}},   // C: bass C2, oud C3/G2, strum G3-C4-E4
	{-14, {-2, -7}, {5, 10, 17}},   // CHigh: bass C2, oud C3/G2, strum G3-C4-G4
	{-7, {-7, 0}, {5, 9, 12}},      // G: bass G2, oud G2/D3, strum G3-B3-D4
	{-7, {-7, 0}, {5, 12, 17}},     // GHigh: bass G2, oud G2/D3, strum G3-D4-G4
	{-5, {-5, -2}, {7, 10, 14}}     // Am: bass A2, oud A2/C3, strum A3-C4-E4
};
enum : int32 { SunwindDm, SunwindDmHigh, SunwindC, SunwindCHigh, SunwindG, SunwindGHigh, SunwindAm };

static constexpr int32 SunwindHarmony[22] =
{
	SunwindDm, SunwindDmHigh, SunwindC, SunwindCHigh, SunwindG, SunwindGHigh, SunwindAm, SunwindDm,
	SunwindG, SunwindGHigh, SunwindDm, SunwindDmHigh, SunwindC, SunwindG, SunwindAm, SunwindDm,
	SunwindDm, SunwindC, SunwindG, SunwindAm, SunwindCHigh, SunwindDmHigh
};

// Part A soaring open-dune lead (bars 0-7, steps 0..47), relative to D3 (50).
static constexpr FAcLandscapeNote SunwindPartA[] =
{
	{0, 24, 3}, {3, 26, 2}, {5, 27, 1},
	{6, 24, 3}, {9, 19, 3},
	{12, 22, 3}, {15, 24, 2}, {17, 22, 1},
	{18, 19, 2}, {20, 17, 1}, {21, 19, 3},
	{24, 21, 3}, {27, 24, 2}, {29, 26, 1},
	{30, 29, 3}, {33, 26, 2}, {35, 24, 1},
	{36, 22, 3}, {39, 19, 2}, {41, 22, 1},
	{42, 24, 5}
};

// Part B sunlit wind leaps (bars 8-15, steps 48..95), relative to D3 (50).
static constexpr FAcLandscapeNote SunwindPartB[] =
{
	{48, 29, 2}, {50, 26, 1}, {51, 24, 3},
	{54, 21, 2}, {56, 24, 1}, {57, 29, 3},
	{60, 31, 3}, {63, 27, 2}, {65, 26, 1},
	{66, 24, 5},
	{72, 26, 2}, {74, 24, 1}, {75, 22, 3},
	{78, 24, 2}, {80, 26, 1}, {81, 29, 3},
	{84, 26, 2}, {86, 24, 1}, {87, 22, 2}, {89, 19, 1},
	{90, 24, 5}
};

// Part A' triumphant return (bars 16-21, steps 96..131), relative to D3 (50).
static constexpr FAcLandscapeNote SunwindPartAPrime[] =
{
	{96, 24, 3}, {99, 26, 2}, {101, 27, 1},
	{102, 29, 3}, {105, 26, 2}, {107, 22, 1},
	{108, 24, 3}, {111, 21, 2}, {113, 17, 1},
	{114, 19, 3}, {117, 22, 2}, {119, 24, 1},
	{120, 26, 2}, {122, 24, 1}, {123, 22, 2}, {125, 19, 1},
	{126, 24, 6}
};

// ConcertFlute harmony lift joining Violin on Part A' climax (bars 16-21).
static constexpr FAcLandscapeNote SunwindFluteLift[] =
{
	{96, 27, 3}, {99, 29, 3},
	{102, 31, 3}, {105, 29, 3},
	{108, 29, 3}, {111, 26, 3},
	{114, 24, 3}, {117, 26, 3},
	{120, 29, 3}, {123, 26, 3},
	{126, 24, 6}
};

// Closing flute shimmer on bars 20-21 in non-duet statements.
static constexpr FAcLandscapeNote SunwindFluteClose[] =
{
	{120, 29, 3}, {123, 26, 3},
	{126, 24, 6}
};

// Seven twenty-two-bar statements (about 185 s) plus eight rest bars (about 10 s).
static constexpr FAcSunwindStatement SunwindPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.96f},
	{true, false, false, 0.78f},
	{false, false, true, 0.98f},
	{false, true, true, 1.00f},
	{false, false, false, 0.94f},
	{false, false, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(SunwindPlan) == AcDesertSunwindTrack.Statements);

static constexpr float SunwindUnitDb[6] = {0.0f, -2.8f, -1.8f, -0.9f, -2.8f, -1.6f};
static constexpr float SunwindPhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.4f};
static constexpr float SunwindClosingFade[6] = {0.88f, 0.78f, 0.68f, 0.58f, 0.50f, 0.42f};

static int32 SunwindPitch(int32 Semitones, bool bDark)
{
	// Under threat E -> Eb and B -> Bb, turning D Dorian into D Phrygian.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	return Semitones - (bDark && (PitchClass == 2 || PitchClass == 9) ? 1 : 0);
}

void FAcMusicRenderer::AddDesertSunwind(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDesertSunwindTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcSunwindStatement& Plan = SunwindPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 21;
	const float Fade = Position.bClosing && StatementBar >= 16 ? SunwindClosingFade[StatementBar - 16] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (SunwindUnitDb[Unit] + SunwindPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float SunwindMakeup = 0.94f;

	const FAcSunwindChord& Chord = SunwindChords[SunwindHarmony[StatementBar]];

	// Bouncy ContrabassPizzicato bassline (omitted when heavy creatures are near).
	if (!bHeavy && (Unit == 0 || (!bLastBar && (Unit == 3 || Unit == 5))))
	{
		const float Weight = Unit == 0 ? 1.00f : Unit == 3 ? 0.72f : 0.55f;
		const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.08f);
		AddVoice(ETimbre::ContrabassPizzicato, SunwindPitch(Chord.Bass, bDarkMode),
			0.042f * Weight * Level * SunwindMakeup * Touch.Lift, 2.5f * EighthSeconds(),
			-0.14f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Low Oud rhythmic anchor (units 0, 2, 3, 5; resolves on bar 21).
	if (Unit == 0 || (!bLastBar && (Unit == 2 || Unit == 3 || Unit == 5)))
	{
		const int32 Tone = (Unit == 0 || Unit == 3) ? Chord.Oud[0] : Chord.Oud[1];
		const float Weight = Unit == 0 ? 1.00f : Unit == 3 ? 0.82f : Unit == 2 ? 0.72f : 0.68f;
		const FHumanTouch Touch = GetHumanTouch(2, 0.007f, 0.08f);
		AddVoice(ETimbre::Oud, SunwindPitch(Tone, bDarkMode),
			0.044f * Weight * Level * SunwindMakeup * Touch.Lift, 2.0f * EighthSeconds(),
			-0.24f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Crisp Strumstick saz-like 6/8 riff.
	if (!bLastBar)
	{
		static constexpr int32 StrumOrder[6] = {0, 1, 2, 1, 0, 2};
		static constexpr float StrumWeights[6] = {0.95f, 0.65f, 0.78f, 0.85f, 0.65f, 0.78f};
		const FHumanTouch Touch = GetHumanTouch(3, 0.007f, 0.08f);
		AddVoice(ETimbre::Strumstick, SunwindPitch(Chord.Strum[StrumOrder[Unit]], bDarkMode),
			0.038f * StrumWeights[Unit] * Level * SunwindMakeup * Touch.Lift, 1.8f * EighthSeconds(),
			0.24f, true, ELayer::Ambient, Touch.LateSeconds);
	}
	else if (Unit == 0)
	{
		const FHumanTouch Touch = GetHumanTouch(3, 0.007f, 0.08f);
		AddVoice(ETimbre::Strumstick, 12, 0.040f * Plan.Energy * Fade * SunwindMakeup * Touch.Lift,
			4.0f * EighthSeconds(), 0.24f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Violin and ConcertFlute trading Part A and Part B; Violin returns gently on interlude A'.
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::ConcertFlute : ETimbre::Violin;
		const ETimbre LeadB = Plan.bSwap ? ETimbre::Violin : ETimbre::ConcertFlute;
		for (const FAcLandscapeNote& Note : SunwindPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(5, 0.008f, 0.06f);
				// Avoid Flute dipping to G4 (17, 2 st from 69/64) smoothly: 17 is still within 2 st of A4=69!
				const float Gain = LeadA == ETimbre::Violin ? 0.064f : 0.052f;
				AddVoice(LeadA, SunwindPitch(Note.Semitones, bDarkMode),
					Gain * Level * SunwindMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.16f,
					-0.10f, true, ELayer::Ambient, Touch.LateSeconds, 0.032f);
				break;
			}
		}
		for (const FAcLandscapeNote& Note : SunwindPartB)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.06f);
				const float Gain = LeadB == ETimbre::Violin ? 0.064f : 0.052f;
				AddVoice(LeadB, SunwindPitch(Note.Semitones, bDarkMode),
					Gain * Level * SunwindMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.16f,
					0.16f, true, ELayer::Ambient, Touch.LateSeconds, 0.030f);
				break;
			}
		}
	}

	// Part A' soaring return (bars 16-21): Violin carries the theme; ConcertFlute lifts on duet/closing.
	for (const FAcLandscapeNote& Note : SunwindPartAPrime)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.06f);
			AddVoice(ETimbre::Violin, SunwindPitch(Note.Semitones, bDarkMode),
				(Plan.bInterlude ? 0.052f : 0.064f) * Level * SunwindMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.18f, -0.10f, true, ELayer::Ambient, Touch.LateSeconds, 0.035f);
			break;
		}
	}
	if (!Plan.bInterlude)
	{
		const TConstArrayView<FAcLandscapeNote> LiftNotes = Plan.bDuet
			? TConstArrayView<FAcLandscapeNote>(SunwindFluteLift)
			: TConstArrayView<FAcLandscapeNote>(SunwindFluteClose);
		for (const FAcLandscapeNote& Note : LiftNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.008f, 0.06f);
				AddVoice(ETimbre::ConcertFlute, SunwindPitch(Note.Semitones, bDarkMode),
					0.044f * Level * SunwindMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.18f,
					0.16f, true, ELayer::Ambient, Touch.LateSeconds, 0.030f);
				break;
			}
		}
	}

	// Lively Darbuka 6/8 bounce + CongaOpen (omitted on heavy creatures) + Tambourine shimmer.
	if (!bLastBar)
	{
		if (Unit == 0)
		{
			const FHumanTouch Hit = GetHumanTouch(9, 0.006f, 0.10f);
			AddVoice(ETimbre::Darbuka, -18, 0.028f * Level * DrumScale * SunwindMakeup * Hit.Lift,
				0.35f, -0.06f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		else if (Unit == 2 || Unit == 3 || Unit == 5)
		{
			const float Weight = Unit == 3 ? 0.72f : Unit == 5 ? 0.52f : 0.48f;
			const FHumanTouch Hit = GetHumanTouch(10, 0.006f, 0.12f);
			AddVoice(ETimbre::Darbuka, 0, 0.020f * Weight * Level * DrumScale * SunwindMakeup * Hit.Lift,
				0.22f, Unit == 3 ? 0.10f : 0.15f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		if (!bHeavy && !Plan.bInterlude && StatementBar >= 2 && (Unit == 0 || Unit == 4))
		{
			const FHumanTouch Hit = GetHumanTouch(11, 0.007f, 0.10f);
			AddVoice(ETimbre::CongaOpen, 0, (Unit == 0 ? 0.022f : 0.015f) * Level * DrumScale * SunwindMakeup * Hit.Lift,
				0.32f, -0.18f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		if (!Plan.bInterlude && (StatementBar >= 8 || Plan.bDuet) && (Unit == 3 || (Unit == 5 && StatementBar % 2 == 1 && !bDarkMode)))
		{
			const FHumanTouch Hit = GetHumanTouch(12, 0.006f, 0.10f);
			AddVoice(ETimbre::Tambourine, 0, (Unit == 3 ? 0.024f : 0.015f) * Level * DrumScale * SunwindMakeup * Hit.Lift,
				0.22f, 0.28f, false, ELayer::Ambient, Hit.LateSeconds);
		}
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::Darbuka, -18, 0.026f * Plan.Energy * Fade * DrumScale * SunwindMakeup,
			0.55f, -0.06f, false, ELayer::Ambient);
		if (!Plan.bInterlude)
		{
			AddVoice(ETimbre::Tambourine, 0, 0.020f * Plan.Energy * Fade * DrumScale * SunwindMakeup,
				0.40f, 0.28f, false, ELayer::Ambient);
		}
	}

	// Meter-native Desert town proximity overlay: festive finger cymbal shimmer on phrase starts near a city.
	const float Activity = GetTownTrackActivity();
	if (Activity >= 0.001f && !bLastBar && Unit == 0 && (StatementBar == 0 || StatementBar == 8 || StatementBar == 16))
	{
		AddVoice(ETimbre::FingerCymbal, 0, 0.010f * Activity * Plan.Energy * SunwindMakeup,
			2.4f, 0.34f, false, ELayer::Ambient);
	}
}
