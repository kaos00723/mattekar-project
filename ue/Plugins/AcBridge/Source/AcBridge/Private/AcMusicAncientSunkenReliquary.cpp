#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Ancient's luminous arcane-vault track, "Sunken Reliquary": 4/4 at quarter = 74 in D Lydian
// (RootMidi = 50), four twelve-bar statements (about 156 s) plus three rest bars (about 10 s).
// Felt OsirisPiano and OsirisPianoPedal arpeggios, shimmering ConcertHarp and antique DanTranh
// ripples over breathing ViolaSection open fifths, subtle HandChimes and soft Part B
// FrameDrumSmall, with noble Horn and velvety ClarinetChalumeau trading soaring airs. Under
// active threat (bThreatened) D Lydian shifts to clean D-minor/open-fifth dark voicings keeping
// piano, harp and viola body alive; OsirisPianoPedal ducks to 55% and yields to heavy creatures,
// and FrameDrumSmall drops to 40%.

namespace
{
	struct FAcReliquaryChord
	{
		int32 Pedal;
		int32 Piano[4];
		int32 Harp[4];
		int32 Dan[3];
		int32 Violas[2];
	};

	struct FAcReliquaryStatement
	{
		// Piano, harp, dan tranh, violas and chimes carry Part A; ClarinetChalumeau enters Part B.
		bool bInterlude;
		// Swap Part A and Part B between Horn and ClarinetChalumeau (octave-adjusted to each range).
		bool bSwap;
		// Partner closing harmony on bars 10-11 (low Horn under ClarinetChalumeau, zero unison).
		bool bFull;
		float Energy;
	};
}

// Luminous D Lydian chords relative to D3 (MIDI 50): D, E, A, Bm, F#m.
static constexpr FAcReliquaryChord ReliquaryChords[] =
{
	{-12, {0, 7, 12, 16}, {7, 12, 16, 19}, {12, 16, 19}, {0, 7}},     // D
	{-10, {2, 6, 9, 14}, {6, 9, 14, 18}, {14, 18, 21}, {2, 9}},       // E
	{-5, {-1, 7, 11, 14}, {7, 11, 14, 19}, {11, 14, 19}, {0, 7}},     // A/C#
	{-3, {-3, 4, 9, 12}, {4, 9, 12, 16}, {9, 12, 16}, {-3, 4}},       // Bm
	{-8, {4, 7, 11, 16}, {7, 11, 16, 19}, {11, 16, 19}, {0, 7}},      // F#m
	{-5, {-5, 2, 7, 11}, {2, 7, 11, 14}, {11, 14, 19}, {0, 7}}        // A
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcReliquaryChord ReliquaryDarkChords[] =
{
	{-12, {0, 7, 12, 15}, {7, 12, 15, 19}, {12, 15, 19}, {0, 7}},     // Dm
	{-14, {-2, 5, 10, 12}, {5, 10, 12, 17}, {10, 12, 17}, {0, 7}},    // C5/open
	{-12, {0, 7, 10, 15}, {7, 10, 15, 19}, {10, 12, 19}, {0, 7}},     // Dm7
	{-4, {-4, 3, 8, 12}, {3, 8, 12, 15}, {8, 12, 15}, {-2, 5}},       // Bb
	{-9, {3, 7, 10, 15}, {7, 10, 15, 19}, {10, 15, 19}, {3, 10}},     // F
	{-7, {-7, 0, 5, 8}, {0, 5, 8, 12}, {8, 12, 17}, {0, 5}}           // Gm
};
enum : int32 { RelD, RelE, RelAC, RelBm, RelFsm, RelA };

static constexpr int32 ReliquaryHarmony[12] =
{
	RelD, RelE, RelD, RelAC, RelBm, RelE,
	RelE, RelFsm, RelBm, RelA, RelE, RelD
};

// Noble Horn Part A in luminous D Lydian (bars 0-5, steps 0..47), relative to D3 (50) (MIDI 50..59).
static constexpr FAcLandscapeNote ReliquaryPartA[] =
{
	{0, 0, 4}, {4, 4, 3}, {7, 6, 1},
	{8, 7, 4}, {12, 6, 4},
	{16, 4, 4}, {20, 7, 2}, {22, 6, 2},
	{24, 7, 6},
	{32, 9, 4}, {36, 7, 2}, {38, 4, 2},
	{40, 6, 4}, {44, 2, 4}
};

// Velvety ClarinetChalumeau Part B answer (bars 6-11, steps 48..95), relative to D3 (50) (MIDI 61..69).
static constexpr FAcLandscapeNote ReliquaryPartB[] =
{
	{48, 14, 4}, {52, 18, 2}, {54, 19, 2},
	{56, 16, 4}, {60, 11, 4},
	{64, 12, 4}, {68, 16, 2}, {70, 14, 2},
	{72, 11, 4}, {76, 14, 4},
	{80, 18, 4}, {84, 16, 2}, {86, 14, 2},
	{88, 12, 8}
};

// Low Horn closing counter-harmony on bars 10-11 in full statements (MIDI 50..57, zero unison with Clarinet).
static constexpr FAcLandscapeNote ReliquaryCloseHorn[] =
{
	{80, 2, 4}, {84, 7, 4},
	{88, 0, 8}
};

// Four twelve-bar statements (about 156 s) plus three rest bars (about 10 s).
static constexpr FAcReliquaryStatement ReliquaryPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.96f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f}
};
static_assert(UE_ARRAY_COUNT(ReliquaryPlan) == AcAncientSunkenReliquaryTrack.Statements);

static constexpr float ReliquaryUnitDb[8] = {0.0f, -2.8f, -1.4f, -2.9f, -0.7f, -2.7f, -1.5f, -2.9f};
static constexpr float ReliquaryPhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.3f};
static constexpr float ReliquaryClosingFade[3] = {0.86f, 0.68f, 0.50f};

static int32 ReliquaryPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat shift D Lydian to clean D minor: F# -> F (4 -> 3), G# -> G (6 -> 5),
	// B -> Bb (9 -> 8), C# -> C (11 -> 10), and lift E -> F (2 -> 3) to avoid Eb-vs-A tritones.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	const bool bLower = PitchClass == 4 || PitchClass == 6 || PitchClass == 9 || PitchClass == 11;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddAncientSunkenReliquary(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcAncientSunkenReliquaryTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcReliquaryStatement& Plan = ReliquaryPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 11;
	const float Fade = Position.bClosing && StatementBar >= 9 ? ReliquaryClosingFade[StatementBar - 9] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (ReliquaryUnitDb[Unit] + ReliquaryPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bThreatened ? 0.40f : 1.0f;
	constexpr float ReliquaryMakeup = 0.87f;

	const int32 ChordIdx = ReliquaryHarmony[StatementBar];
	const FAcReliquaryChord& Chord = bThreatened ? ReliquaryDarkChords[ChordIdx] : ReliquaryChords[ChordIdx];

	// Felt OsirisPianoPedal anchor (yields to heavy creatures; ducks to 55% in combat).
	if (!bHeavy && Unit == 0)
	{
		const FHumanTouch Touch = GetHumanTouch(1, 0.010f, 0.06f);
		const float BassScale = bThreatened ? 0.55f : 1.0f;
		AddVoice(ETimbre::OsirisPianoPedal, Chord.Pedal,
			0.036f * Plan.Energy * Fade * BassScale * ReliquaryMakeup * Touch.Lift,
			7.2f * EighthSeconds(), -0.10f, true, ELayer::Ambient, Touch.LateSeconds, 0.012f);
	}

	// Breathing ViolaSection fifths on phrase starts (bars 0, 4, 6, 10; every 2 bars in combat).
	if (Unit == 0 && (bThreatened ? (StatementBar % 2 == 0) : (StatementBar == 0 || StatementBar == 4 || StatementBar == 6 || StatementBar == 10)))
	{
		const float ViolaGain = bThreatened ? 0.022f : 0.016f;
		const float ViolaDur = bThreatened ? (14.0f * EighthSeconds()) : (13.0f * EighthSeconds());
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Touch = GetHumanTouch(2 + Voice, 0.024f, 0.08f);
			AddVoice(ETimbre::ViolaSection, Chord.Violas[Voice],
				ViolaGain * Plan.Energy * Fade * ReliquaryMakeup * Touch.Lift, ViolaDur,
				Voice == 0 ? -0.30f : 0.30f, true, ELayer::Ambient, Touch.LateSeconds + Voice * 0.03f,
				bThreatened ? 0.35f : 0.85f);
		}
	}

	// Felt OsirisPiano, shimmering ConcertHarp and antique DanTranh ripples.
	if (!bLastBar || bThreatened)
	{
		if ((Unit & 1) == 0)
		{
			const int32 PIdx = Unit / 2;
			const float PW = Unit == 0 ? 1.00f : Unit == 4 ? 0.86f : Unit == 2 ? 0.78f : 0.72f;
			const FHumanTouch Touch = GetHumanTouch(5, 0.008f, 0.08f);
			AddVoice(ETimbre::OsirisPiano, Chord.Piano[PIdx],
				(bThreatened ? 0.048f : 0.044f) * PW * Level * ReliquaryMakeup * Touch.Lift,
				5.2f * EighthSeconds(), -0.18f, true, ELayer::Ambient, Touch.LateSeconds, 0.012f);
		}
		else
		{
			const int32 HIdx = Unit / 2;
			const float HW = Unit == 3 ? 0.80f : Unit == 5 ? 0.76f : Unit == 1 ? 0.72f : 0.64f;
			const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[HIdx],
				0.034f * HW * Level * ReliquaryMakeup * Touch.Lift,
				4.4f * EighthSeconds(), 0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (Unit == 2 || Unit == 5 || Unit == 7)
		{
			const int32 DIdx = Unit == 2 ? 0 : Unit == 5 ? 1 : 2;
			const float DW = Unit == 5 ? 0.76f : Unit == 2 ? 0.68f : 0.60f;
			const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.08f);
			AddVoice(ETimbre::DanTranh, Chord.Dan[DIdx],
				0.026f * DW * Level * ReliquaryMakeup * Touch.Lift,
				3.2f * EighthSeconds(), 0.28f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else
	{
		if ((Unit & 1) == 0)
		{
			static constexpr int32 ClosePiano[4] = {0, 7, 12, 16};
			static constexpr float CloseW[4] = {0.92f, 0.82f, 0.84f, 0.74f};
			AddVoice(ETimbre::OsirisPiano, ClosePiano[Unit / 2],
				0.044f * CloseW[Unit / 2] * Plan.Energy * Fade * ReliquaryMakeup,
				8.0f * EighthSeconds(), -0.18f, true, ELayer::Ambient, 0.0f, 0.012f);
		}
		if (Unit == 0 || Unit == 2 || Unit == 4)
		{
			const int32 HNote = Unit == 0 ? 12 : Unit == 2 ? 16 : 19;
			AddVoice(ETimbre::ConcertHarp, HNote,
				0.034f * (Unit == 0 ? 0.86f : 0.76f) * Plan.Energy * Fade * ReliquaryMakeup,
				7.0f * EighthSeconds(), 0.22f, true, ELayer::Ambient);
		}
		if (Unit == 0)
		{
			AddVoice(ETimbre::DanTranh, 16, 0.026f * 0.76f * Plan.Energy * Fade * ReliquaryMakeup,
				6.0f * EighthSeconds(), 0.28f, true, ELayer::Ambient);
		}
	}

	// Subtle HandChimes bell resonance on bars 0, 4, 8, 11.
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 8 || StatementBar == 11))
	{
		const int32 ChimeNote = StatementBar == 0 ? 16 : StatementBar == 4 ? 19 : StatementBar == 8 ? 21 : 24;
		AddVoice(ETimbre::HandChimes, ReliquaryPitch(ChimeNote, bThreatened),
			0.022f * Plan.Energy * Fade * ReliquaryMakeup, 9.0f * EighthSeconds(),
			-0.28f, true, ELayer::Ambient, 0.0f, 0.015f);
	}

	// Noble Horn and velvety ClarinetChalumeau trading Part A and Part B.
	const float LeadScale = bThreatened ? 0.86f : 1.0f;
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : ReliquaryPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
				if (Plan.bSwap)
				{
					// ClarinetChalumeau takes Part A one octave up (D3..B3 -> D4..B4, MIDI 62..71).
					AddVoice(ETimbre::ClarinetChalumeau, ReliquaryPitch(Note.Semitones + 12, bThreatened),
						0.050f * Level * LeadScale * ReliquaryMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.30f, -0.12f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.060f);
				}
				else
				{
					AddVoice(ETimbre::Horn, ReliquaryPitch(Note.Semitones, bThreatened),
						0.052f * Level * LeadScale * ReliquaryMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.34f, -0.12f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.075f);
				}
				break;
			}
		}
	}

	for (const FAcLandscapeNote& Note : ReliquaryPartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(9, 0.010f, 0.06f);
			if (Plan.bSwap && !Plan.bInterlude)
			{
				// Horn takes Part B one octave down (C#4..A4 -> C#3..A3, MIDI 49..57).
				AddVoice(ETimbre::Horn, ReliquaryPitch(Note.Semitones - 12, bThreatened),
					0.050f * Level * LeadScale * ReliquaryMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.34f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.075f);
			}
			else
			{
				AddVoice(ETimbre::ClarinetChalumeau, ReliquaryPitch(Note.Semitones, bThreatened),
					(Plan.bInterlude ? 0.044f : 0.052f) * Level * LeadScale * ReliquaryMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.30f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.060f);
			}
			break;
		}
	}

	// Low Horn closing counter-harmony on bars 10-11 in full statements (zero unison).
	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : ReliquaryCloseHorn)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(10, 0.012f, 0.06f);
				AddVoice(ETimbre::Horn, ReliquaryPitch(Note.Semitones, bThreatened),
					0.036f * Level * LeadScale * ReliquaryMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.35f, -0.20f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.080f);
				break;
			}
		}
	}

	// Soft FrameDrumSmall pulse entering gently in Part B (bars 6-10).
	if (StatementBar >= 6 && StatementBar < 11 && (Unit == 0 || Unit == 4 || Unit == 6))
	{
		const float W = Unit == 0 ? 0.72f : Unit == 4 ? 0.56f : 0.44f;
		const FHumanTouch Touch = GetHumanTouch(11, 0.008f, 0.08f);
		AddVoice(ETimbre::FrameDrumSmall, 0,
			0.018f * W * Level * DrumScale * ReliquaryMakeup * Touch.Lift,
			0.45f, 0.14f, false, ELayer::Ambient, Touch.LateSeconds);
	}
}
