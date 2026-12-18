#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Marsh's warm dawn wetland track, "Misty Bayou": 3/4 at quarter = 62 in D Mixolydian
// (RootMidi = 50), five twelve-bar statements (about 174 s) plus four rest bars (about 12 s).
// Fingerpicked ClassicalGuitar and soft wooden Marimba water-drops over sparse ContrabassPizzicato
// and breathing misty ViolaSection open fifths, with velvety ClarinetChalumeau, low breathy
// ConcertFlute and warm woody Ocarina trading swaying airs; no drums and no OceanDrum wash. Under
// threat (bDarkMode) harmony shifts to clean D-minor/open-fifth dark voicings keeping guitar,
// marimba and viola body alive; ContrabassPizzicato ducks to 55% in combat and yields to heavy creatures.

namespace
{
	struct FAcBayouChord
	{
		int32 Bass;
		int32 Guitar[4];
		int32 Marimba[3];
		int32 Violas[2];
	};

	struct FAcBayouStatement
	{
		// Guitar, marimba and sparse bass carry Part A quietly; Ocarina enters Part B.
		bool bInterlude;
		// Hand Part A to low-register ConcertFlute and Part B to ClarinetChalumeau (zero high whistle).
		bool bSwap;
		// Fuller closing partner harmony on bars 10-11.
		bool bFull;
		float Energy;
	};
}

// Warm humid D Mixolydian chords relative to D3 (MIDI 50): D, C, G, Em.
static constexpr FAcBayouChord BayouChords[] =
{
	{-12, {0, 7, 12, 16}, {7, 12, 16}, {0, 7}},      // D
	{-14, {-2, 5, 10, 14}, {5, 10, 14}, {-2, 5}},    // C
	{-7, {-3, 5, 9, 12}, {5, 9, 12}, {5, 12}},       // G
	{-10, {-3, 2, 9, 14}, {2, 9, 14}, {2, 9}}        // Em
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcBayouChord BayouDarkChords[] =
{
	{-12, {0, 7, 12, 15}, {7, 12, 15}, {0, 7}},      // Dm
	{-14, {-2, 5, 10, 12}, {5, 10, 12}, {0, 7}},     // C5/open
	{-7, {0, 5, 12, 15}, {5, 8, 12}, {0, 5}},        // Gm/D
	{-7, {0, 5, 8, 12}, {5, 8, 12}, {0, 5}}          // Gm
};
enum : int32 { BayouD, BayouC, BayouG, BayouEm };

static constexpr int32 BayouHarmony[12] =
{
	BayouD, BayouC, BayouG, BayouD, BayouEm, BayouG,
	BayouC, BayouG, BayouD, BayouC, BayouG, BayouD
};

// Velvety ClarinetChalumeau Part A melody (bars 0-5, steps 0..35), relative to D3 (50) (MIDI 59..67).
static constexpr FAcLandscapeNote BayouPartA[] =
{
	{0, 12, 3}, {3, 16, 2}, {5, 17, 1},
	{6, 14, 4}, {10, 10, 2},
	{12, 9, 3}, {15, 12, 2}, {17, 14, 1},
	{18, 12, 5},
	{24, 14, 3}, {27, 17, 2}, {29, 16, 1},
	{30, 17, 3}, {33, 12, 3}
};

// Warm woody Ocarina Part B answer (bars 6-11, steps 36..71), relative to D3 (50) (MIDI 71..76, capped at E5).
static constexpr FAcLandscapeNote BayouPartB[] =
{
	{36, 22, 3}, {39, 24, 2}, {41, 26, 1},
	{42, 24, 3}, {45, 21, 3},
	{48, 24, 3}, {51, 26, 2}, {53, 24, 1},
	{54, 22, 4}, {58, 24, 2},
	{60, 21, 3}, {63, 26, 2}, {65, 24, 1},
	{66, 24, 6}
};

// Partner closing harmony on bars 10-11 in full statements (low for ClarinetChalumeau; +12 for ConcertFlute).
static constexpr FAcLandscapeNote BayouCloseLow[] =
{
	{60, 12, 3}, {63, 7, 3},
	{66, 12, 6}
};

// Five twelve-bar statements (about 174 s) plus four rest bars (about 12 s).
static constexpr FAcBayouStatement BayouPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.95f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f},
	{false, true, true, 0.90f}
};
static_assert(UE_ARRAY_COUNT(BayouPlan) == AcMarshMistyBayouTrack.Statements);

static constexpr float BayouUnitDb[6] = {0.0f, -2.7f, -1.3f, -2.8f, -1.6f, -2.9f};
static constexpr float BayouPhraseDb[4] = {0.0f, -1.1f, -0.5f, -1.4f};
static constexpr float BayouClosingFade[3] = {0.84f, 0.66f, 0.48f};

static int32 BayouPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under threat F# -> F, B -> Bb, and E lifts to F (avoiding Eb-vs-A tritones).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	const bool bLower = PitchClass == 4 || PitchClass == 9;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddMarshMistyBayou(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcMarshMistyBayouTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcBayouStatement& Plan = BayouPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 11;
	const float Fade = Position.bClosing && StatementBar >= 9 ? BayouClosingFade[StatementBar - 9] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (BayouUnitDb[Unit] + BayouPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float BayouMakeup = 0.85f;

	const int32 ChordIdx = BayouHarmony[StatementBar];
	const FAcBayouChord& Chord = bDarkMode ? BayouDarkChords[ChordIdx] : BayouChords[ChordIdx];

	// Sparse ContrabassPizzicato footsteps (yield to heavy creatures; duck to 55% in combat).
	if (!bHeavy && Unit == 0)
	{
		const FHumanTouch Low = GetHumanTouch(1, 0.010f, 0.06f);
		const float BassScale = bDarkMode ? 0.55f : 1.0f;
		AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
			0.036f * Plan.Energy * Fade * BassScale * BayouMakeup * Low.Lift, 4.2f * EighthSeconds(),
			-0.14f, true, ELayer::Ambient, Low.LateSeconds);
	}

	// Breathing misty ViolaSection swells on phrase starts (bars 0, 4, 6, 10; every bar in combat).
	if (Unit == 0 && (bDarkMode || StatementBar == 0 || StatementBar == 4 || StatementBar == 6 || StatementBar == 10))
	{
		const float ViolaGain = bDarkMode ? 0.024f : 0.016f;
		const float ViolaDur = bDarkMode ? (6.0f * EighthSeconds() + 0.35f) : (10.5f * EighthSeconds());
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(2 + Voice, 0.025f, 0.08f);
			AddVoice(ETimbre::ViolaSection, Chord.Violas[Voice],
				ViolaGain * Plan.Energy * Fade * BayouMakeup * Viola.Lift, ViolaDur,
				Voice == 0 ? -0.28f : 0.28f, true, ELayer::Ambient, Viola.LateSeconds + Voice * 0.03f,
				bDarkMode ? 0.35f : 0.90f);
		}
	}

	// Fingerpicked ClassicalGuitar and soft wooden Marimba water-drops.
	if (!bLastBar || bDarkMode)
	{
		int32 GuitarIdx = -1;
		float GuitarW = 0.0f;
		if (Unit == 0) { GuitarIdx = 0; GuitarW = 1.00f; }
		else if (Unit == 2) { GuitarIdx = 1; GuitarW = 0.78f; }
		else if (Unit == 4) { GuitarIdx = 2; GuitarW = 0.84f; }
		else if (Unit == 5) { GuitarIdx = 3; GuitarW = 0.64f; }
		if (GuitarIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(5, 0.010f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[GuitarIdx],
				(bDarkMode ? 0.050f : 0.044f) * GuitarW * Level * BayouMakeup * Touch.Lift,
				4.2f * EighthSeconds(), -0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}

		if (Unit == 1 || Unit == 3 || Unit == 5)
		{
			const int32 MarIdx = Unit / 2;
			const float MarW = Unit == 3 ? 0.80f : Unit == 1 ? 0.72f : 0.68f;
			const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.08f);
			AddVoice(ETimbre::Marimba, Chord.Marimba[MarIdx],
				0.028f * MarW * Level * BayouMakeup * Touch.Lift,
				2.8f * EighthSeconds(), 0.26f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else
	{
		if (Unit <= 3)
		{
			static constexpr int32 CloseGuitar[4] = {0, 7, 12, 16};
			static constexpr float CloseW[4] = {0.95f, 0.80f, 0.85f, 0.72f};
			AddVoice(ETimbre::ClassicalGuitar, CloseGuitar[Unit],
				0.044f * CloseW[Unit] * Plan.Energy * Fade * BayouMakeup, 6.0f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient);
		}
		if (Unit == 0 || Unit == 2)
		{
			AddVoice(ETimbre::Marimba, Unit == 0 ? 12 : 19,
				0.028f * (Unit == 0 ? 0.88f : 0.74f) * Plan.Energy * Fade * BayouMakeup,
				4.5f * EighthSeconds(), 0.26f, true, ELayer::Ambient);
		}
	}

	// ClarinetChalumeau, low ConcertFlute and warm Ocarina trading Part A and Part B.
	const float LeadScale = bDarkMode ? 0.86f : 1.0f;
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : BayouPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.012f, 0.06f);
				if (Plan.bSwap)
				{
					// Low breathy ConcertFlute takes Part A in its natural warm octave (B3..G4, MIDI 59..67).
					AddVoice(ETimbre::ConcertFlute, BayouPitch(Note.Semitones, bDarkMode),
						0.058f * Level * LeadScale * BayouMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.30f, -0.12f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.070f);
				}
				else
				{
					AddVoice(ETimbre::ClarinetChalumeau, BayouPitch(Note.Semitones, bDarkMode),
						0.054f * Level * LeadScale * BayouMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.30f, -0.12f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.060f);
				}
				break;
			}
		}
	}

	for (const FAcLandscapeNote& Note : BayouPartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.012f, 0.06f);
			if (Plan.bSwap && !Plan.bInterlude)
			{
				// ClarinetChalumeau takes Part B one octave down (B4..E5 -> B3..E4, -12, MIDI 59..64).
				AddVoice(ETimbre::ClarinetChalumeau, BayouPitch(Note.Semitones - 12, bDarkMode),
					0.052f * Level * LeadScale * BayouMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.30f, 0.16f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.060f);
			}
			else
			{
				AddVoice(ETimbre::Ocarina, BayouPitch(Note.Semitones, bDarkMode),
					(Plan.bInterlude ? 0.038f : 0.044f) * Level * LeadScale * BayouMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.28f, 0.16f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.055f);
			}
			break;
		}
	}

	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : BayouCloseLow)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
				if (Plan.bSwap)
				{
					// Airy ConcertFlute fifth/octave echo above ClarinetChalumeau (D5 -> A4 -> D5, MIDI 69..74).
					AddVoice(ETimbre::ConcertFlute, BayouPitch(Note.Semitones + 12, bDarkMode),
						0.038f * Level * LeadScale * BayouMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.30f, -0.20f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.075f);
				}
				else
				{
					// Low ClarinetChalumeau harmony under Ocarina (D4 -> A3 -> D4, MIDI 57..62).
					AddVoice(ETimbre::ClarinetChalumeau, BayouPitch(Note.Semitones, bDarkMode),
						0.038f * Level * LeadScale * BayouMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.30f, -0.20f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.065f);
				}
				break;
			}
		}
	}
}
