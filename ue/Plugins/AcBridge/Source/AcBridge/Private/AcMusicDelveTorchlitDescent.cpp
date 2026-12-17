#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Delve's driving expedition track, "Torchlit Descent": 4/4 at quarter = 106 in D Dorian
// (RootMidi = 50), five sixteen-bar statements (about 181 s) plus four rest bars (about 9 s).
// Brisk ClassicalGuitar, Strumstick and CelloSpiccatoSoft ostinato over ContrabassPizzicato,
// Cajon, TomMalletTuned and muted RopeSnareOff, with proud Oboe answered by woody Reed (bassoon)
// and soaring Violin. Under active threat (bThreatened) harmony switches to clean D-minor/open-fifth
// dark voicings (avoiding Eb-vs-A tritones), low strings duck to 60%, ambient percussion drops to
// 40%, and heavy creatures omit ContrabassPizzicato, CelloSpiccatoSoft, Cajon and TomMalletTuned.

namespace
{
	struct FAcDescentChord
	{
		int32 Bass;
		int32 Spic[2];
		int32 Guitar[4];
		int32 Strum[4];
	};

	struct FAcDescentStatement
	{
		// Ostinato strings, guitar and light drums drive Part A alone; Reed and Violin enter Part B.
		bool bInterlude;
		// Swap Part A between Oboe and Violin for fresh expedition timbre.
		bool bSwap;
		// Full descent: Oboe harmony joins Violin on bars 14-15.
		bool bFull;
		float Energy;
	};
}

// D Dorian chords relative to D3 (MIDI 50): Dm, C, G, F, Am.
static constexpr FAcDescentChord DescentChords[] =
{
	{-12, {-12, -5}, {0, 7, 12, 15}, {0, 7, 12, 19}},     // Dm
	{-14, {-14, -7}, {-2, 5, 10, 14}, {2, 5, 10, 17}},    // C
	{-7, {-7, 0}, {-3, 5, 9, 12}, {0, 5, 9, 17}},         // G
	{-9, {-9, -2}, {-5, 3, 7, 10}, {3, 7, 10, 15}},       // F
	{-5, {-5, 0}, {-5, 2, 7, 10}, {2, 7, 14, 19}}         // Am
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcDescentChord DescentDarkChords[] =
{
	{-12, {-12, -5}, {0, 7, 12, 15}, {0, 7, 12, 19}},     // Dm
	{-14, {-14, -7}, {-2, 5, 10, 12}, {0, 5, 10, 17}},    // C5/open
	{-7, {-7, 0}, {0, 5, 12, 15}, {0, 5, 12, 17}},        // Gm/D
	{-9, {-9, -2}, {-5, 3, 7, 10}, {3, 7, 10, 15}},       // F
	{-12, {-12, -5}, {0, 7, 10, 15}, {0, 7, 12, 19}}      // Dm7 (replaces Am/Eb tritone)
};
enum : int32 { DescDm, DescC, DescG, DescF, DescAm };

static constexpr int32 DescentHarmony[16] =
{
	DescDm, DescC, DescG, DescDm, DescF, DescC, DescAm, DescDm,
	DescG, DescDm, DescC, DescG, DescF, DescG, DescAm, DescDm
};

// Proud Oboe Part A melody (bars 0-7, steps 0..63), relative to D3 (50) (MIDI 60..72).
static constexpr FAcLandscapeNote DescentPartA[] =
{
	{0, 12, 3}, {3, 15, 2}, {5, 19, 3},
	{8, 17, 4}, {12, 14, 4},
	{16, 17, 3}, {19, 21, 2}, {21, 19, 3},
	{24, 12, 6},
	{32, 19, 3}, {35, 22, 2}, {37, 19, 3},
	{40, 17, 3}, {43, 14, 2}, {45, 10, 3},
	{48, 14, 3}, {51, 19, 2}, {53, 17, 3},
	{56, 12, 6}
};

// Woody Reed (bassoon) Part B answer (bars 8-11, steps 64..95), relative to D3 (50) (MIDI 53..62).
static constexpr FAcLandscapeNote DescentReedB[] =
{
	{64, 5, 3}, {67, 9, 2}, {69, 12, 3},
	{72, 7, 4}, {76, 3, 4},
	{80, 5, 3}, {83, 10, 2}, {85, 7, 3},
	{88, 5, 6}
};

// Soaring Violin Part B crest (bars 12-15, steps 96..127), relative to D3 (50) (MIDI 67..74).
static constexpr FAcLandscapeNote DescentViolinB[] =
{
	{96, 19, 3}, {99, 22, 2}, {101, 24, 3},
	{104, 21, 3}, {107, 17, 2}, {109, 21, 3},
	{112, 22, 2}, {114, 21, 2}, {116, 19, 2}, {118, 17, 2},
	{120, 24, 7}
};

// Proud Oboe closing harmony under Violin on bars 14-15 in full statements.
static constexpr FAcLandscapeNote DescentOboeClose[] =
{
	{112, 19, 4}, {116, 15, 4},
	{120, 12, 7}
};

// Five sixteen-bar statements (about 181 s) plus four rest bars (about 9 s).
static constexpr FAcDescentStatement DescentPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.96f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f},
	{false, true, true, 0.92f}
};
static_assert(UE_ARRAY_COUNT(DescentPlan) == AcDelveTorchlitDescentTrack.Statements);

static constexpr float DescentUnitDb[8] = {0.0f, -2.5f, -1.4f, -2.4f, -0.7f, -2.5f, -1.4f, -2.5f};
static constexpr float DescentPhraseDb[4] = {0.0f, -1.0f, -0.5f, -1.4f};
static constexpr float DescentClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

static int32 DescentPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat lower B -> Bb and lift E -> F (avoiding Eb-vs-A tritones).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	return Semitones - (PitchClass == 9 ? 1 : 0);
}

void FAcMusicRenderer::AddDelveTorchlitDescent(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDelveTorchlitDescentTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcDescentStatement& Plan = DescentPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 15;
	const float Fade = Position.bClosing && StatementBar >= 12 ? DescentClosingFade[StatementBar - 12] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (DescentUnitDb[Unit] + DescentPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bThreatened ? 0.40f : 1.0f;
	constexpr float DescentMakeup = 1.07f;

	const int32 ChordIdx = DescentHarmony[StatementBar];
	const FAcDescentChord& Chord = bThreatened ? DescentDarkChords[ChordIdx] : DescentChords[ChordIdx];

	// ContrabassPizzicato and CelloSpiccatoSoft driving pulse (yield to heavy creatures; duck to 60% in combat).
	if (!bHeavy)
	{
		const float LowScale = bThreatened ? 0.60f : 1.0f;
		if (Unit == 0 || ((!bLastBar || bThreatened) && Unit == 4))
		{
			const FHumanTouch Touch = GetHumanTouch(1, 0.007f, 0.08f);
			AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
				0.040f * (Unit == 0 ? 1.0f : 0.74f) * Level * LowScale * DescentMakeup * Touch.Lift,
				2.8f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if ((!bLastBar || bThreatened) && (Unit == 0 || Unit == 2 || Unit == 3 || Unit == 4 || Unit == 6))
		{
			const int32 Idx = (Unit == 2 || Unit == 6) ? 1 : 0;
			const float Weight = Unit == 0 ? 1.00f : Unit == 4 ? 0.88f : Unit == 3 ? 0.82f : Unit == 6 ? 0.76f : 0.72f;
			const FHumanTouch Touch = GetHumanTouch(2, 0.007f, 0.08f);
			AddVoice(ETimbre::CelloSpiccatoSoft, Chord.Spic[Idx],
				0.036f * Weight * Level * LowScale * DescentMakeup * Touch.Lift, 1.5f * EighthSeconds(),
				-0.24f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// Brisk ClassicalGuitar and Strumstick ostinato.
	if (!bLastBar || bThreatened)
	{
		if (Unit % 2 == 0)
		{
			static constexpr float GuitarW[4] = {0.95f, 0.74f, 0.84f, 0.76f};
			const int32 Idx = Unit / 2;
			const FHumanTouch Touch = GetHumanTouch(3, 0.008f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[Idx],
				(bThreatened ? 0.044f : 0.040f) * GuitarW[Idx] * Level * DescentMakeup * Touch.Lift,
				2.5f * EighthSeconds(), -0.18f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		int32 StrumIdx = -1;
		float StrumW = 0.0f;
		if (Unit == 0) { StrumIdx = 0; StrumW = 0.90f; }
		else if (Unit == 3) { StrumIdx = 1; StrumW = 0.78f; }
		else if (Unit == 4) { StrumIdx = 2; StrumW = 0.84f; }
		else if (Unit == 6) { StrumIdx = 3; StrumW = 0.70f; }
		else if (Unit == 7) { StrumIdx = 1; StrumW = 0.56f; }
		if (StrumIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(4, 0.008f, 0.08f);
			AddVoice(ETimbre::Strumstick, Chord.Strum[StrumIdx],
				0.032f * StrumW * Level * DescentMakeup * Touch.Lift, 2.0f * EighthSeconds(),
				0.24f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::ClassicalGuitar, 0, 0.042f * Plan.Energy * Fade * DescentMakeup,
			5.5f * EighthSeconds(), -0.18f, true, ELayer::Ambient);
		AddVoice(ETimbre::Strumstick, 12, 0.034f * Plan.Energy * Fade * DescentMakeup,
			5.5f * EighthSeconds(), 0.24f, true, ELayer::Ambient);
	}

	// Proud Oboe Part A (swaps with Violin in alternate statements; rests in interlude).
	const float LeadScale = bThreatened ? 0.90f : 1.0f;
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::Violin : ETimbre::Oboe;
		for (const FAcLandscapeNote& Note : DescentPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.06f);
				AddVoice(LeadA, DescentPitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.056f : 0.054f) * Level * LeadScale * DescentMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, Plan.bSwap ? 0.055f : 0.040f);
				break;
			}
		}
	}

	// Woody Reed (bassoon) answer on bars 8-11 and soaring Violin crest on bars 12-15.
	for (const FAcLandscapeNote& Note : DescentReedB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.06f);
			AddVoice(ETimbre::Reed, DescentPitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.048f : 0.056f) * Level * LeadScale * DescentMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.20f, -0.16f, true, ELayer::Ambient,
				Touch.LateSeconds, 0.045f);
			break;
		}
	}

	for (const FAcLandscapeNote& Note : DescentViolinB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.008f, 0.06f);
			AddVoice(ETimbre::Violin, DescentPitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.048f : 0.058f) * Level * LeadScale * DescentMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.24f, 0.14f, true, ELayer::Ambient,
				Touch.LateSeconds, 0.055f);
			break;
		}
	}

	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : DescentOboeClose)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.008f, 0.06f);
				AddVoice(ETimbre::Oboe, DescentPitch(Note.Semitones, bThreatened),
					0.042f * Level * LeadScale * DescentMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, -0.16f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.040f);
				break;
			}
		}
	}

	// Cajon, muted RopeSnareOff and TomMalletTuned expedition percussion.
	if (!bLastBar)
	{
		if (!bHeavy && (Unit == 0 || Unit == 3 || Unit == 4))
		{
			const float Weight = Unit == 0 ? 0.95f : Unit == 4 ? 0.80f : 0.62f;
			const FHumanTouch Touch = GetHumanTouch(10, 0.008f, 0.08f);
			AddVoice(ETimbre::Cajon, 0,
				0.032f * Weight * Level * DrumScale * DescentMakeup * Touch.Lift, 0.45f,
				-0.08f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!Plan.bInterlude && (Unit == 2 || Unit == 6))
		{
			const FHumanTouch Touch = GetHumanTouch(11, 0.008f, 0.08f);
			AddVoice(ETimbre::RopeSnareOff, 0,
				0.020f * (Unit == 2 ? 0.58f : 0.62f) * Level * DrumScale * DescentMakeup * Touch.Lift, 0.30f,
				0.14f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!bHeavy && !Plan.bInterlude && StatementBar % 2 == 1 && (Unit == 6 || Unit == 7))
		{
			const FHumanTouch Touch = GetHumanTouch(12, 0.008f, 0.08f);
			AddVoice(ETimbre::TomMalletTuned, Unit == 6 ? -12 : -5,
				0.022f * (Unit == 6 ? 0.66f : 0.52f) * Level * DrumScale * DescentMakeup * Touch.Lift,
				1.1f * EighthSeconds(), -0.22f, false, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 && !bHeavy)
	{
		AddVoice(ETimbre::Cajon, 0, 0.032f * Plan.Energy * Fade * DrumScale * DescentMakeup,
			0.65f, -0.08f, false, ELayer::Ambient);
	}
}
