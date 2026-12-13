#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Desert's ancient sun-bleached ruins track, "Sandstone Ruins": 3/4 at quarter = 68 in D Hijaz
// (RootMidi = 50), five fourteen-bar statements (about 185 s) plus four rest bars (about 11 s).
// DanTranh silk-road zither ostinato (every D Hijaz tone within 1 semitone of a recorded root)
// and DanTranhTremolo heat-haze accents under a noble Bowed cello lament answered by breathy
// BassRecorder (ney color), deep Contrabass and ViolaSection drone, sparse Darbuka 3/4
// processional, and warm OceanDrum wind wash. Under threat F-sharp lowers to F (D Phrygian),
// ambient Darbuka steps back, and heavy creatures duck Contrabass to 55%.

namespace
{
	struct FAcRuinsChord
	{
		int32 Bass;
		int32 Violas[2];
		int32 DanTranh[4];
		// Two chord tones inside the Oud's recorded low range ({43..50} = {-7..0}) for town proximity.
		int32 TownOud[2];
	};

	struct FAcRuinsStatement
	{
		// Bowed cello rests in Part A so DanTranh, strings and OceanDrum breathe before the ney enters.
		bool bInterlude;
		// DanTranhTremolo heat-haze accents ring on key phrase turns.
		bool bTremolo;
		// Steady Darbuka from bar 0 instead of entering at bar 2.
		bool bProcessional;
		float Energy;
	};
}

// D Hijaz stately 3/4 chords relative to D3 (MIDI 50): D, Eb/D, Cm, Gm.
static constexpr FAcRuinsChord RuinsChords[] =
{
	{-12, {0, 7}, {0, 7, 12, 16}, {0, -5}},    // D(Hijaz)
	{-12, {1, 8}, {1, 8, 13, 17}, {-7, -4}},   // Eb/D
	{-14, {-2, 5}, {-2, 5, 10, 13}, {-2, -7}}, // Cm
	{-7, {5, 8}, {5, 8, 12, 17}, {-7, -4}}     // Gm
};
enum : int32 { RuinsD, RuinsEb, RuinsCm, RuinsGm };

static constexpr int32 RuinsHarmony[14] =
{
	RuinsD, RuinsEb, RuinsCm, RuinsD, RuinsGm, RuinsEb, RuinsCm, RuinsD,
	RuinsGm, RuinsCm, RuinsEb, RuinsGm, RuinsEb, RuinsD
};

// Noble Bowed cello Hijaz lament (bars 0-7 and closing echo bars 12-13), relative to D3 (50).
static constexpr FAcLandscapeNote RuinsCelloNotes[] =
{
	{0, 0, 3}, {3, 4, 2}, {5, 5, 1},
	{6, 8, 3}, {9, 5, 2}, {11, 4, 1},
	{12, 1, 3}, {15, 5, 2}, {17, 4, 1},
	{18, 0, 5},
	{24, 5, 3}, {27, 8, 2}, {29, 12, 1},
	{30, 8, 3}, {33, 5, 2}, {35, 4, 1},
	{36, 10, 3}, {39, 8, 2}, {41, 5, 1},
	{42, 4, 2}, {44, 1, 1}, {45, 0, 3},
	{72, 1, 3}, {75, 4, 2}, {77, 1, 1},
	{78, 0, 6}
};

// Breathy BassRecorder (ney color) answer (bars 8-12, steps 48..77), relative to D3 (50).
static constexpr FAcLandscapeNote RuinsNeyNotes[] =
{
	{48, 17, 3}, {51, 16, 2}, {53, 13, 1},
	{54, 10, 3}, {57, 13, 2}, {59, 16, 1},
	{60, 17, 3}, {63, 19, 2}, {65, 17, 1},
	{66, 16, 2}, {68, 13, 1}, {69, 12, 3},
	{72, 13, 2}, {74, 12, 4}
};

// DanTranhTremolo heat-haze shimmering accents at key harmonic turns (bars 1, 3, 5, 10, 12).
static constexpr FAcLandscapeNote RuinsTremoloNotes[] =
{
	{6, 13, 4}, {18, 16, 4}, {30, 13, 4}, {60, 13, 4}, {72, 13, 4}
};

// Five fourteen-bar statements (about 185 s) plus four rest bars (about 11 s).
static constexpr FAcRuinsStatement RuinsPlan[] =
{
	{false, true, false, 0.88f},
	{false, true, true, 0.96f},
	{true, false, false, 0.78f},
	{false, true, true, 1.00f},
	{false, true, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(RuinsPlan) == AcDesertSandstoneRuinsTrack.Statements);

static constexpr float RuinsUnitDb[6] = {0.0f, -2.5f, -1.2f, -2.6f, -1.5f, -2.8f};
static constexpr float RuinsPhraseDb[4] = {0.0f, -1.1f, -0.5f, -1.5f};
static constexpr float RuinsClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.45f};

static int32 RuinsPitch(int32 Semitones, bool bDark)
{
	// Under threat F-sharp lowers to F (D Phrygian); Eb stays.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	return Semitones - (bDark && PitchClass == 4 ? 1 : 0);
}

void FAcMusicRenderer::AddDesertSandstoneRuins(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDesertSandstoneRuinsTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcRuinsStatement& Plan = RuinsPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 13;
	const float Fade = Position.bClosing && StatementBar >= 10 ? RuinsClosingFade[StatementBar - 10] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (RuinsUnitDb[Unit] + RuinsPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 6.0f * EighthSeconds();
	const float Swell = Position.PieceBar == 0 ? 0.75f : 0.25f;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float RuinsMakeup = 1.12f;

	const FAcRuinsChord& Chord = RuinsChords[RuinsHarmony[StatementBar]];

	// Deep Contrabass and warm ViolaSection drone on bar downbeats.
	if (Unit == 0)
	{
		const FHumanTouch Low = GetHumanTouch(1, 0.02f, 0.06f);
		const float BassScale = bHeavy ? 0.55f : 1.0f;
		AddVoice(ETimbre::Contrabass, RuinsPitch(Chord.Bass, bDarkMode),
			0.030f * Plan.Energy * Fade * BassScale * RuinsMakeup * Low.Lift,
			BarSeconds + 0.30f, -0.14f, true, ELayer::Ambient, Low.LateSeconds, Swell);
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(2 + Voice, 0.025f, 0.08f);
			AddVoice(ETimbre::ViolaSection, RuinsPitch(Chord.Violas[Voice], bDarkMode),
				0.017f * Plan.Energy * Fade * RuinsMakeup * Viola.Lift, BarSeconds + 0.30f,
				Voice == 0 ? -0.22f : 0.22f, true, ELayer::Ambient, Viola.LateSeconds + Voice * 0.025f, Swell + 0.08f);
		}
	}

	// DanTranh silk-road zither ostinato (units 0, 2, 3, 4, 5; closing roll on bar 13).
	if (!bLastBar)
	{
		int32 ToneIndex = -1;
		float Weight = 0.0f;
		if (Unit == 0) { ToneIndex = 0; Weight = 1.00f; }
		else if (Unit == 2) { ToneIndex = 1; Weight = 0.76f; }
		else if (Unit == 3) { ToneIndex = 2; Weight = 0.85f; }
		else if (Unit == 4) { ToneIndex = 3; Weight = 0.80f; }
		else if (Unit == 5) { ToneIndex = 2; Weight = 0.65f; }
		if (ToneIndex >= 0)
		{
			const FHumanTouch Pluck = GetHumanTouch(5, 0.010f, 0.08f);
			AddVoice(ETimbre::DanTranh, RuinsPitch(Chord.DanTranh[ToneIndex], bDarkMode),
				0.042f * Weight * Level * RuinsMakeup * Pluck.Lift, 3.2f * EighthSeconds(),
				0.24f, true, ELayer::Ambient, Pluck.LateSeconds);
		}
	}
	else if (Unit <= 3)
	{
		static constexpr float RollWeights[4] = {1.00f, 0.80f, 0.85f, 0.72f};
		const FHumanTouch Pluck = GetHumanTouch(6, 0.010f, 0.08f);
		AddVoice(ETimbre::DanTranh, RuinsPitch(Chord.DanTranh[Unit], bDarkMode),
			0.042f * RollWeights[Unit] * Plan.Energy * Fade * RuinsMakeup * Pluck.Lift,
			5.0f * EighthSeconds(), 0.24f, true, ELayer::Ambient, Pluck.LateSeconds);
	}

	// DanTranhTremolo heat-haze accents.
	if (Plan.bTremolo)
	{
		for (const FAcLandscapeNote& Note : RuinsTremoloNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.012f, 0.06f);
				AddVoice(ETimbre::DanTranhTremolo, RuinsPitch(Note.Semitones, bDarkMode),
					0.026f * Level * RuinsMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.30f,
					0.32f, true, ELayer::Ambient, Touch.LateSeconds, 0.06f);
				break;
			}
		}
	}

	// Noble Bowed cello Hijaz lament (rests in Part A of the interlude) and BassRecorder ney answer.
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : RuinsCelloNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.012f, 0.06f);
				AddVoice(ETimbre::Bowed, RuinsPitch(Note.Semitones, bDarkMode),
					0.056f * Level * RuinsMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.22f,
					-0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.08f);
				break;
			}
		}
	}
	for (const FAcLandscapeNote& Note : RuinsNeyNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
			AddVoice(ETimbre::BassRecorder, RuinsPitch(Note.Semitones, bDarkMode),
				(Plan.bInterlude ? 0.046f : 0.058f) * Level * RuinsMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.20f, -0.22f, true, ELayer::Ambient, Touch.LateSeconds, 0.05f);
			break;
		}
	}

	// Sparse stately Darbuka 3/4 processional + OceanDrum warm wind wash.
	if (!Plan.bInterlude && (StatementBar >= 2 || Plan.bProcessional))
	{
		if (Unit == 0)
		{
			const FHumanTouch Hit = GetHumanTouch(10, 0.008f, 0.10f);
			AddVoice(ETimbre::Darbuka, -18, 0.028f * Level * DrumScale * RuinsMakeup * Hit.Lift,
				bLastBar ? 0.65f : 0.48f, -0.10f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		else if (!bLastBar && Unit == 3)
		{
			const FHumanTouch Hit = GetHumanTouch(11, 0.008f, 0.12f);
			AddVoice(ETimbre::Darbuka, 0, 0.016f * Level * DrumScale * RuinsMakeup * Hit.Lift,
				0.28f, 0.18f, false, ELayer::Ambient, Hit.LateSeconds);
		}
		else if (!bLastBar && Unit == 5 && StatementBar % 2 == 1 && !bDarkMode)
		{
			const FHumanTouch Hit = GetHumanTouch(12, 0.008f, 0.12f);
			AddVoice(ETimbre::Darbuka, 0, 0.011f * Level * DrumScale * RuinsMakeup * Hit.Lift,
				0.22f, 0.22f, false, ELayer::Ambient, Hit.LateSeconds);
		}
	}
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 8 || StatementBar == 12))
	{
		AddVoice(ETimbre::OceanDrum, 0, 0.014f * Plan.Energy * Fade * RuinsMakeup, 3.2f,
			StatementBar % 8 == 0 ? -0.28f : 0.28f, false, ELayer::Ambient);
	}

	// Meter-native Desert town proximity overlay: warm oud murmur near a city.
	const float Activity = GetTownTrackActivity();
	if (Activity >= 0.001f && !bLastBar && (!Position.bClosing || StatementBar < 12))
	{
		if (Unit == 0 || Unit == 3)
		{
			AddVoice(ETimbre::Oud, Chord.TownOud[Unit == 0 ? 0 : 1], 0.024f * Activity * Plan.Energy * RuinsMakeup,
				2.5f * EighthSeconds(), -0.28f, true, ELayer::Ambient);
		}
	}
}
