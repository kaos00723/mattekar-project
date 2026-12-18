#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Ancient's stately temple-march track, "Falatacot Procession": 4/4 at quarter = 82 in D Aeolian
// (RootMidi = 50), five twelve-bar statements (about 176 s) plus three rest bars (about 9 s).
// Deep Contrabass and FolkHarpLow foundation, low RenaissanceOrgan open fifths, ClassicalGuitar
// and HarpsichordLute ostinato, measured GiantHandDrum, soft Timpani accents and rare ConcertGong
// swells under noble Horn and dark expressive Bowed cello. Under active threat (bThreatened)
// harmony tightens to clean D-minor/open-fifth voicings (avoiding Eb-vs-A tritones), bass ducks
// to 55%, ambient drums drop to 40%, and heavy creatures clear Contrabass, FolkHarpLow,
// GiantHandDrum and Timpani while ducking RenaissanceOrgan to 55%.

namespace
{
	struct FAcFalatacotChord
	{
		int32 Bass;
		int32 FolkHarp;
		int32 Organ[2];
		int32 Guitar[4];
		int32 Lute[3];
	};

	struct FAcFalatacotStatement
	{
		// Low strings, organ, guitar, lute and drums carry Part A; Bowed cello enters Part B.
		bool bInterlude;
		// Swap Part A and Part B between Horn and Bowed cello (same baritone register).
		bool bSwap;
		// Partner closing harmony on bars 10-11 (distinct timbre and pitches, zero unison).
		bool bFull;
		float Energy;
	};
}

// Stately D Aeolian chords relative to D3 (MIDI 50): Dm, Bb, C, Gm, A(open).
static constexpr FAcFalatacotChord FalatacotChords[] =
{
	{-12, -12, {-5, 0}, {0, 7, 12, 15}, {7, 12, 15}},       // Dm
	{-4, -4, {-4, 3}, {-4, 3, 8, 12}, {8, 12, 15}},         // Bb
	{-2, -7, {-2, 5}, {-2, 5, 10, 14}, {5, 10, 14}},        // C
	{-7, -7, {-7, 0}, {-7, 0, 5, 8}, {5, 8, 12}},           // Gm
	{-5, -5, {-5, 2}, {-5, 2, 7, 14}, {7, 10, 14}}          // A(open)
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcFalatacotChord FalatacotDarkChords[] =
{
	{-12, -12, {-5, 0}, {0, 7, 12, 15}, {7, 12, 15}},       // Dm
	{-4, -4, {-4, 3}, {-4, 3, 8, 12}, {8, 12, 15}},         // Bb
	{-2, -7, {0, 7}, {-2, 5, 10, 12}, {5, 10, 12}},         // C5/open
	{-7, -7, {-7, 0}, {-7, 0, 5, 8}, {5, 8, 12}},           // Gm
	{-12, -12, {-5, 0}, {0, 7, 10, 15}, {7, 10, 12}}        // Dm7/open
};
enum : int32 { FalDm, FalBb, FalC, FalGm, FalA };

static constexpr int32 FalatacotHarmony[12] =
{
	FalDm, FalBb, FalC, FalDm, FalGm, FalA,
	FalBb, FalC, FalDm, FalGm, FalC, FalDm
};

// Noble Horn Part A melody (bars 0-5, steps 0..47), relative to D3 (50) (MIDI 50..58).
static constexpr FAcLandscapeNote FalatacotPartA[] =
{
	{0, 0, 4}, {4, 3, 2}, {6, 5, 2},
	{8, 8, 4}, {12, 7, 4},
	{16, 5, 4}, {20, 3, 2}, {22, 2, 2},
	{24, 0, 6},
	{32, 5, 4}, {36, 8, 2}, {38, 7, 2},
	{40, 7, 4}, {44, 2, 4}
};

// Deep expressive Bowed cello Part B answer (bars 6-11, steps 48..95), relative to D3 (50) (MIDI 50..62).
static constexpr FAcLandscapeNote FalatacotPartB[] =
{
	{48, 8, 4}, {52, 10, 2}, {54, 12, 2},
	{56, 10, 4}, {60, 5, 4},
	{64, 7, 4}, {68, 10, 2}, {70, 8, 2},
	{72, 5, 4}, {76, 3, 4},
	{80, 5, 4}, {84, 7, 2}, {86, 2, 2},
	{88, 0, 8}
};

// Distinct partner closing harmony on bars 10-11 in full statements (zero unison with Part B).
static constexpr FAcLandscapeNote FalatacotClosePartner[] =
{
	{80, 10, 4}, {84, 10, 4},
	{88, 7, 8}
};

// Five twelve-bar statements (about 176 s) plus three rest bars (about 9 s).
static constexpr FAcFalatacotStatement FalatacotPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.96f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f},
	{false, true, true, 0.88f}
};
static_assert(UE_ARRAY_COUNT(FalatacotPlan) == AcAncientFalatacotProcessionTrack.Statements);

static constexpr float FalatacotUnitDb[8] = {0.0f, -2.8f, -1.3f, -2.9f, -0.6f, -2.7f, -1.4f, -2.9f};
static constexpr float FalatacotPhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.3f};
static constexpr float FalatacotClosingFade[3] = {0.86f, 0.68f, 0.50f};

static int32 FalatacotPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat lift E -> F (pc 2 -> 3) so zero Eb-vs-A tritones clash with combat stingers.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	return PitchClass == 2 ? Semitones + 1 : Semitones;
}

void FAcMusicRenderer::AddAncientFalatacotProcession(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcAncientFalatacotProcessionTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcFalatacotStatement& Plan = FalatacotPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 11;
	const float Fade = Position.bClosing && StatementBar >= 9 ? FalatacotClosingFade[StatementBar - 9] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (FalatacotUnitDb[Unit] + FalatacotPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bThreatened ? 0.40f : 1.0f;
	constexpr float FalatacotMakeup = 0.69f;

	const int32 ChordIdx = FalatacotHarmony[StatementBar];
	const FAcFalatacotChord& Chord = bThreatened ? FalatacotDarkChords[ChordIdx] : FalatacotChords[ChordIdx];

	// Deep Contrabass and FolkHarpLow foundation (yield to heavy creatures; duck to 55% in combat).
	if (!bHeavy)
	{
		const float BassScale = bThreatened ? 0.55f : 1.0f;
		if (Unit == 0)
		{
			const FHumanTouch Touch = GetHumanTouch(1, 0.012f, 0.06f);
			AddVoice(ETimbre::Contrabass, Chord.Bass,
				0.036f * Plan.Energy * Fade * BassScale * FalatacotMakeup * Touch.Lift,
				7.0f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds, 0.14f);
		}
		if (Unit == 0 || ((!bLastBar || bThreatened) && Unit == 4))
		{
			const FHumanTouch Touch = GetHumanTouch(2, 0.008f, 0.06f);
			AddVoice(ETimbre::FolkHarpLow, Chord.FolkHarp,
				0.038f * (Unit == 0 ? 1.0f : 0.72f) * Level * BassScale * FalatacotMakeup * Touch.Lift,
				(Unit == 0 ? 4.5f : 3.5f) * EighthSeconds(), 0.14f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// Dark RenaissanceOrgan open fifths on even bars (ducks to 55% for heavy creatures).
	if (Unit == 0 && (StatementBar % 2 == 0))
	{
		const float OrganScale = bHeavy ? 0.55f : (bThreatened ? 1.15f : 1.0f);
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Touch = GetHumanTouch(3 + Voice, 0.018f, 0.06f);
			AddVoice(ETimbre::RenaissanceOrgan, Chord.Organ[Voice],
				0.020f * Plan.Energy * Fade * OrganScale * FalatacotMakeup * Touch.Lift,
				14.0f * EighthSeconds(), Voice == 0 ? -0.24f : 0.24f, true, ELayer::Ambient,
				Touch.LateSeconds + Voice * 0.02f, bThreatened ? 0.28f : 0.40f);
		}
	}

	// ClassicalGuitar and HarpsichordLute stone-hall procession ostinato.
	if (!bLastBar || bThreatened)
	{
		if ((Unit & 1) == 0)
		{
			const int32 GIdx = Unit / 2;
			const float GW = Unit == 0 ? 1.00f : Unit == 4 ? 0.86f : Unit == 2 ? 0.78f : 0.74f;
			const FHumanTouch Touch = GetHumanTouch(5, 0.008f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[GIdx],
				(bThreatened ? 0.048f : 0.044f) * GW * Level * FalatacotMakeup * Touch.Lift,
				3.8f * EighthSeconds(), -0.20f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		else
		{
			const int32 LIdx = Unit == 1 ? 0 : Unit == 3 ? 1 : Unit == 5 ? 2 : 1;
			const float LW = Unit == 3 ? 0.74f : Unit == 5 ? 0.70f : Unit == 1 ? 0.66f : 0.56f;
			const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.08f);
			AddVoice(ETimbre::HarpsichordLute, Chord.Lute[LIdx],
				0.028f * LW * Level * FalatacotMakeup * Touch.Lift,
				2.2f * EighthSeconds(), 0.24f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else
	{
		if (Unit == 0 || Unit == 2 || Unit == 4)
		{
			const int32 GNote = Unit == 0 ? 0 : Unit == 2 ? 7 : 12;
			AddVoice(ETimbre::ClassicalGuitar, GNote,
				0.044f * (Unit == 0 ? 0.92f : 0.82f) * Plan.Energy * Fade * FalatacotMakeup,
				7.0f * EighthSeconds(), -0.20f, true, ELayer::Ambient);
		}
		if (Unit == 0)
		{
			AddVoice(ETimbre::HarpsichordLute, 12, 0.028f * 0.76f * Plan.Energy * Fade * FalatacotMakeup,
				5.0f * EighthSeconds(), 0.24f, true, ELayer::Ambient);
		}
	}

	// Noble Horn and dark Bowed cello trading Part A and Part B (same baritone register).
	const float LeadScale = bThreatened ? 0.86f : 1.0f;
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::Bowed : ETimbre::Horn;
		for (const FAcLandscapeNote& Note : FalatacotPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.06f);
				AddVoice(LeadA, FalatacotPitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.056f : 0.052f) * Level * LeadScale * FalatacotMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.32f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, Plan.bSwap ? 0.080f : 0.070f);
				break;
			}
		}
	}

	const ETimbre LeadB = (Plan.bSwap && !Plan.bInterlude) ? ETimbre::Horn : ETimbre::Bowed;
	for (const FAcLandscapeNote& Note : FalatacotPartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
			const float BaseGain = (Plan.bSwap && !Plan.bInterlude) ? 0.050f : (Plan.bInterlude ? 0.046f : 0.056f);
			AddVoice(LeadB, FalatacotPitch(Note.Semitones, bThreatened),
				BaseGain * Level * LeadScale * FalatacotMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.34f, 0.14f, true, ELayer::Ambient,
				Touch.LateSeconds, (Plan.bSwap && !Plan.bInterlude) ? 0.070f : 0.080f);
			break;
		}
	}

	// Partner closing harmony on bars 10-11 in full statements (distinct timbre and pitches).
	if (Plan.bFull && !Plan.bInterlude)
	{
		const ETimbre Partner = Plan.bSwap ? ETimbre::Bowed : ETimbre::Horn;
		for (const FAcLandscapeNote& Note : FalatacotClosePartner)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
				AddVoice(Partner, FalatacotPitch(Note.Semitones, bThreatened),
					0.036f * Level * LeadScale * FalatacotMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.34f, -0.20f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.080f);
				break;
			}
		}
	}

	// Measured GiantHandDrum, soft Timpani accents and rare ConcertGong swells.
	if (!bHeavy)
	{
		if (!bLastBar && (Unit == 0 || Unit == 4 || Unit == 6))
		{
			const float W = Unit == 0 ? 0.90f : Unit == 4 ? 0.72f : 0.56f;
			const FHumanTouch Touch = GetHumanTouch(10, 0.008f, 0.08f);
			AddVoice(ETimbre::GiantHandDrum, 0,
				0.028f * W * Level * DrumScale * FalatacotMakeup * Touch.Lift,
				0.65f, -0.10f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		else if (bLastBar && Unit == 0)
		{
			AddVoice(ETimbre::GiantHandDrum, 0,
				0.028f * 0.88f * Plan.Energy * Fade * DrumScale * FalatacotMakeup,
				0.80f, -0.10f, false, ELayer::Ambient);
		}
		if (!bLastBar && Unit == 0 && (StatementBar == 0 || StatementBar == 3 || StatementBar == 6 || StatementBar == 9))
		{
			const FHumanTouch Touch = GetHumanTouch(11, 0.008f, 0.06f);
			AddVoice(ETimbre::Timpani, -3,
				0.026f * Plan.Energy * Fade * DrumScale * FalatacotMakeup * Touch.Lift,
				2.2f * EighthSeconds(), 0.16f, false, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 6))
	{
		AddVoice(ETimbre::ConcertGong, 0,
			0.022f * Plan.Energy * Fade * (bThreatened ? 0.50f : 1.0f) * FalatacotMakeup,
			7.5f, 0.0f, false, ELayer::Ambient, 0.0f, 0.65f);
	}
}
