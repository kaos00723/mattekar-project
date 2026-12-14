#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Snow's sunlit alpine peak track, "Frozen Ridge": 3/4 at quarter = 66 in D Mixolydian/Major
// (RootMidi = 50), four fourteen-bar statements (about 153 s) plus four rest bars (about 11 s).
// Noble French Horn and distant MutedHorn valley echoes trading with sweeping Violin and
// ViolinSection over Contrabass and ViolaSection open fifths, ConcertHarp arpeggios, distant
// alpine TubularBells2 tolls, and SuspendedCymbal high-altitude wind; no drums. Under threat
// D Mixolydian/Major darkens into clean D-minor chord voicings and melodies (avoiding Eb-vs-A
// tritones) that keep the harp and alpine string body full alongside combat drives and stingers;
// Contrabass ducks to 55% in combat and yields to heavy creatures.

namespace
{
	struct FAcRidgeChord
	{
		int32 Bass;
		int32 Violas[2];
		int32 Harp[4];
	};

	struct FAcRidgeStatement
	{
		// ConcertHarp, strings, bells and cymbal carry Part A quietly before solo violin enters Part B.
		bool bInterlude;
		// Full alpine statement: flowing six-eighth harp and fuller ViolinSection support.
		bool bFull;
		float Energy;
	};
}

// Sunlit alpine D Mixolydian/Major chords relative to D3 (MIDI 50): D, C, G, Em, A, Bm.
static constexpr FAcRidgeChord RidgeChords[] =
{
	{-12, {0, 7}, {0, 7, 12, 16}},     // D
	{-14, {-2, 5}, {-2, 5, 10, 14}},   // C
	{-7, {5, 9}, {-7, 0, 5, 9}},       // G
	{-10, {2, 9}, {2, 5, 9, 14}},      // Em
	{-5, {2, 7}, {-5, 2, 7, 14}},      // A(open)
	{-3, {4, 9}, {-3, 4, 9, 12}}       // Bm
};
// Clean D-minor/Phrygian combat voicings (keeps full alpine string/harp body with zero A-Eb tritones or Bb-vs-A rubs).
static constexpr FAcRidgeChord RidgeDarkChords[] =
{
	{-12, {0, 7}, {0, 7, 12, 15}},     // Dm
	{-14, {-2, 5}, {-2, 5, 10, 12}},   // Cm/open
	{-7, {5, 8}, {-7, 0, 5, 8}},       // Gm
	{-7, {0, 5}, {0, 5, 8, 12}},       // Gm/D
	{-12, {0, 7}, {0, 7, 10, 15}},     // Dm7 (replaces A-Eb tritone)
	{-12, {0, 7}, {0, 3, 7, 12}}       // Dm (clean under D/A stinger and Part B Violin)
};
enum : int32 { RidgeD, RidgeC, RidgeG, RidgeEm, RidgeA, RidgeBm };

static constexpr int32 RidgeHarmony[14] =
{
	RidgeD, RidgeC, RidgeG, RidgeD, RidgeEm, RidgeG, RidgeA, RidgeD,
	RidgeG, RidgeA, RidgeBm, RidgeG, RidgeC, RidgeD
};

// Noble French Horn alpine melody (bars 0-7) and warm closing cadence (bars 12-13), relative to D3 (50).
static constexpr FAcLandscapeNote RidgeHornNotes[] =
{
	{0, 0, 3}, {3, 7, 3},
	{6, 10, 4}, {10, 7, 2},
	{12, 9, 3}, {15, 7, 2}, {17, 5, 1},
	{18, 4, 5},
	{24, 5, 3}, {27, 9, 2}, {29, 7, 1},
	{30, 9, 3}, {33, 12, 3},
	{36, 10, 3}, {39, 9, 2}, {41, 7, 1},
	{42, 0, 5},
	{72, 5, 3}, {75, 7, 3},
	{78, 0, 6}
};

// Distant MutedHorn alpine valley echoes (bars 3, 7, 11).
static constexpr FAcLandscapeNote RidgeMutedHornNotes[] =
{
	{20, 12, 4}, {44, 12, 4}, {68, 12, 4}
};

// Sweeping sunlit Violin expanse in Part B (bars 8-13, steps 48..83), relative to D3 (50).
static constexpr FAcLandscapeNote RidgeViolinNotes[] =
{
	{48, 21, 3}, {51, 24, 2}, {53, 26, 1},
	{54, 26, 3}, {57, 24, 2}, {59, 23, 1},
	{60, 24, 3}, {63, 28, 2}, {65, 31, 1},
	{66, 29, 3}, {69, 24, 3},
	{72, 26, 3}, {75, 24, 2}, {77, 22, 1},
	{78, 24, 6}
};

// Warm ViolinSection sustained harmony under Part B (bars 8-13).
static constexpr FAcLandscapeNote RidgeViolinSectionNotes[] =
{
	{48, 17, 6}, {54, 14, 6}, {60, 16, 6}, {66, 17, 6}, {72, 14, 6}, {78, 16, 6}
};

// Distant alpine TubularBells2 tolls (native roots G4=17, B4=21, D5=24).
static constexpr FAcLandscapeNote RidgeBellNotes[] =
{
	{0, 24, 5}, {24, 17, 5}, {48, 21, 5}, {78, 24, 6}
};

// Four fourteen-bar statements (about 153 s) plus four rest bars (about 11 s).
static constexpr FAcRidgeStatement RidgePlan[] =
{
	{false, false, 0.88f},
	{false, true, 0.98f},
	{true, false, 0.78f},
	{false, true, 0.92f}
};
static_assert(UE_ARRAY_COUNT(RidgePlan) == AcSnowFrozenRidgeTrack.Statements);

static constexpr float RidgeUnitDb[6] = {0.0f, -2.5f, -1.2f, -2.6f, -1.5f, -2.8f};
static constexpr float RidgePhraseDb[4] = {0.0f, -1.1f, -0.5f, -1.5f};
static constexpr float RidgeClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.45f};

static int32 RidgePitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under threat F-sharp, B and C-sharp lower into D minor while E lifts to F (avoiding Eb5-vs-A tritones).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	const bool bLower = PitchClass == 4 || PitchClass == 9 || PitchClass == 11;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddSnowFrozenRidge(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcSnowFrozenRidgeTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcRidgeStatement& Plan = RidgePlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 13;
	const float Fade = Position.bClosing && StatementBar >= 10 ? RidgeClosingFade[StatementBar - 10] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (RidgeUnitDb[Unit] + RidgePhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 6.0f * EighthSeconds();
	const float Swell = Position.PieceBar == 0 ? 0.80f : 0.30f;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float RidgeMakeup = 0.96f;

	const int32 ChordIdx = RidgeHarmony[StatementBar];
	const FAcRidgeChord& Chord = bDarkMode ? RidgeDarkChords[ChordIdx] : RidgeChords[ChordIdx];

	// Contrabass pedal (yields to heavy creatures, ducks to 55% in combat) and ViolaSection fifths.
	if (Unit == 0)
	{
		if (!bHeavy)
		{
			const FHumanTouch Low = GetHumanTouch(1, 0.02f, 0.06f);
			const float BassScale = bDarkMode ? 0.55f : 1.0f;
			AddVoice(ETimbre::Contrabass, Chord.Bass,
				0.028f * Plan.Energy * Fade * BassScale * RidgeMakeup * Low.Lift, BarSeconds + 0.35f,
				-0.14f, true, ELayer::Ambient, Low.LateSeconds, Swell);
		}
		const float ViolaGain = bDarkMode ? 0.024f : 0.017f;
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(2 + Voice, 0.025f, 0.08f);
			AddVoice(ETimbre::ViolaSection, Chord.Violas[Voice],
				ViolaGain * Plan.Energy * Fade * RidgeMakeup * Viola.Lift, BarSeconds + 0.35f,
				Voice == 0 ? -0.24f : 0.24f, true, ELayer::Ambient, Viola.LateSeconds + Voice * 0.03f, Swell + 0.08f);
		}
	}

	// ConcertHarp alpine snow-creek arpeggios.
	if (!bLastBar)
	{
		static constexpr int32 HarpOrder[6] = {0, 1, 2, 3, 2, 1};
		static constexpr float HarpWeights[6] = {1.00f, 0.72f, 0.84f, 0.78f, 0.65f, 0.58f};
		if (Plan.bFull || Unit != 5)
		{
			const FHumanTouch Pluck = GetHumanTouch(5, 0.010f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[HarpOrder[Unit]],
				0.038f * HarpWeights[Unit] * Level * RidgeMakeup * Pluck.Lift, 3.5f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient, Pluck.LateSeconds);
		}
	}
	else if (Unit <= 3)
	{
		static constexpr float RollWeights[4] = {1.00f, 0.80f, 0.85f, 0.74f};
		const FHumanTouch Pluck = GetHumanTouch(6, 0.010f, 0.08f);
		AddVoice(ETimbre::ConcertHarp, Chord.Harp[Unit],
			0.038f * RollWeights[Unit] * Plan.Energy * Fade * RidgeMakeup * Pluck.Lift,
			5.5f * EighthSeconds(), -0.22f, true, ELayer::Ambient, Pluck.LateSeconds);
	}

	// Noble French Horn opening and distant MutedHorn echoes (Horn rests in interlude).
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : RidgeHornNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.012f, 0.06f);
				AddVoice(ETimbre::Horn, RidgePitch(Note.Semitones, bDarkMode),
					0.056f * Level * RidgeMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.25f,
					-0.16f, true, ELayer::Ambient, Touch.LateSeconds, 0.075f);
				break;
			}
		}
	}
	for (const FAcLandscapeNote& Note : RidgeMutedHornNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.014f, 0.08f);
			AddVoice(ETimbre::MutedHorn, RidgePitch(Note.Semitones, bDarkMode),
				0.022f * Level * RidgeMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.35f,
				0.38f, true, ELayer::Ambient, Touch.LateSeconds, 0.14f);
			break;
		}
	}

	// Sweeping sunlit Violin and ViolinSection expanse in Part B (ViolinSection yields under threat).
	for (const FAcLandscapeNote& Note : RidgeViolinNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
			AddVoice(ETimbre::Violin, RidgePitch(Note.Semitones, bDarkMode),
				(Plan.bInterlude ? 0.048f : 0.060f) * Level * RidgeMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.28f, 0.16f, true, ELayer::Ambient, Touch.LateSeconds, 0.070f);
			break;
		}
	}
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : RidgeViolinSectionNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(10, 0.02f, 0.08f);
				// Under threat keep ViolinSection on a clean tonic/fifth sustain (D4/G4) with zero Eb-vs-D/A rub.
				const int32 SecPitch = bDarkMode ? (Note.Semitones == 17 ? 17 : 12) : Note.Semitones;
				AddVoice(ETimbre::ViolinSection, SecPitch,
					(Plan.bFull ? 0.020f : 0.016f) * Plan.Energy * Fade * RidgeMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.35f, 0.26f, true, ELayer::Ambient, Touch.LateSeconds, 0.28f);
				break;
			}
		}
	}

	// Distant alpine TubularBells2 tolls and SuspendedCymbal wind swells.
	for (const FAcLandscapeNote& Note : RidgeBellNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(11, 0.010f, 0.08f);
			AddVoice(ETimbre::TubularBells2, RidgePitch(Note.Semitones, bDarkMode),
				0.018f * Plan.Energy * Fade * RidgeMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.80f,
				0.34f, true, ELayer::Ambient, Touch.LateSeconds);
			break;
		}
	}
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 8))
	{
		AddVoice(ETimbre::SuspendedCymbal, 0, 0.011f * Plan.Energy * Fade * RidgeMakeup, 6.5f,
			StatementBar == 0 ? -0.34f : 0.34f, false, ELayer::Ambient);
	}
}
