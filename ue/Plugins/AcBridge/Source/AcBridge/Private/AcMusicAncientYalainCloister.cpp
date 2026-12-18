#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Ancient's reverent sanctuary track, "Yalain Cloister": 3/4 at quarter = 66 in D Dorian
// (RootMidi = 50), five twelve-bar statements (about 164 s) plus four rest bars (about 11 s).
// Warm chamber RenaissanceOrgan open fifths, ConcertHarp and HarpsichordLute stone-hall
// counterpoint over sparse ContrabassPizzicato and distant HandChimes, with plaintive Oboe and
// warm low-register ConcertFlute trading serene airs; no drums. Under active threat (bThreatened)
// harmony shifts to clean D-minor/open-fifth dark voicings keeping organ, harp and lute body
// alive; ContrabassPizzicato ducks to 55% in combat and yields to heavy creatures (while
// RenaissanceOrgan ducks to 55% for heavy creatures).

namespace
{
	struct FAcYalainChord
	{
		int32 Bass;
		int32 Organ[2];
		int32 Harp[4];
		int32 Lute[3];
	};

	struct FAcYalainStatement
	{
		// Organ, harp, lute and chimes carry Part A quietly; ConcertFlute enters Part B.
		bool bInterlude;
		// Swap Part A and Part B between Oboe and low-register ConcertFlute.
		bool bSwap;
		// Partner closing harmony on bars 10-11 (distinct timbre and pitches, zero unison).
		bool bFull;
		float Energy;
	};
}

// Reverent D Dorian chords relative to D3 (MIDI 50): Dm, C, G, Am.
static constexpr FAcYalainChord YalainChords[] =
{
	{-12, {0, 7}, {0, 7, 12, 15}, {7, 12, 15}},       // Dm
	{-14, {-2, 5}, {-2, 5, 10, 14}, {5, 10, 14}},     // C
	{-7, {-3, 5}, {-3, 5, 9, 12}, {5, 9, 12}},        // G
	{-5, {-5, 2}, {-5, 2, 7, 10}, {7, 10, 14}}        // Am
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcYalainChord YalainDarkChords[] =
{
	{-12, {0, 7}, {0, 7, 12, 15}, {7, 12, 15}},       // Dm
	{-14, {0, 7}, {-2, 5, 10, 12}, {5, 10, 12}},      // C5/open
	{-7, {0, 5}, {0, 5, 12, 15}, {5, 8, 12}},         // Gm/D
	{-12, {0, 7}, {0, 7, 10, 15}, {7, 10, 12}}        // Dm7/open (replaces Am/Eb tritone)
};
enum : int32 { YalainDm, YalainC, YalainG, YalainAm };

static constexpr int32 YalainHarmony[12] =
{
	YalainDm, YalainC, YalainG, YalainDm, YalainAm, YalainG,
	YalainC, YalainG, YalainDm, YalainAm, YalainG, YalainDm
};

// Plaintive Oboe Part A melody (bars 0-5, steps 0..35), relative to D3 (50) (MIDI 59..69).
static constexpr FAcLandscapeNote YalainPartA[] =
{
	{0, 12, 3}, {3, 15, 2}, {5, 17, 1},
	{6, 14, 4}, {10, 10, 2},
	{12, 9, 3}, {15, 12, 2}, {17, 14, 1},
	{18, 12, 5},
	{24, 14, 3}, {27, 17, 2}, {29, 19, 1},
	{30, 17, 3}, {33, 12, 3}
};

// Warm low-register ConcertFlute Part B answer (bars 6-11, steps 36..71), relative to D3 (50) (MIDI 62..71).
static constexpr FAcLandscapeNote YalainPartB[] =
{
	{36, 17, 3}, {39, 19, 2}, {41, 21, 1},
	{42, 19, 3}, {45, 17, 3},
	{48, 15, 3}, {51, 19, 2}, {53, 17, 1},
	{54, 14, 4}, {58, 12, 2},
	{60, 17, 3}, {63, 14, 2}, {65, 12, 1},
	{66, 12, 6}
};

// Distinct partner closing harmony on bars 10-11 in full statements (lower on Oboe; upper fifth on Flute).
static constexpr FAcLandscapeNote YalainCloseLow[] =
{
	{60, 12, 3}, {63, 9, 3},
	{66, 7, 6}
};

static constexpr FAcLandscapeNote YalainCloseHigh[] =
{
	{60, 21, 3}, {63, 19, 3},
	{66, 19, 6}
};

// Five twelve-bar statements (about 164 s) plus four rest bars (about 11 s).
static constexpr FAcYalainStatement YalainPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.95f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f},
	{false, true, true, 0.88f}
};
static_assert(UE_ARRAY_COUNT(YalainPlan) == AcAncientYalainCloisterTrack.Statements);

static constexpr float YalainUnitDb[6] = {0.0f, -2.6f, -1.3f, -2.7f, -1.6f, -2.8f};
static constexpr float YalainPhraseDb[4] = {0.0f, -1.1f, -0.5f, -1.4f};
static constexpr float YalainClosingFade[3] = {0.84f, 0.66f, 0.48f};

static int32 YalainPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat lower B -> Bb (pc 9 -> 8) and lift E -> F (pc 2 -> 3) so zero
	// Eb-vs-A tritones clash with combat drives/stingers in D minor.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	return Semitones - (PitchClass == 9 ? 1 : 0);
}

void FAcMusicRenderer::AddAncientYalainCloister(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcAncientYalainCloisterTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcYalainStatement& Plan = YalainPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 11;
	const float Fade = Position.bClosing && StatementBar >= 9 ? YalainClosingFade[StatementBar - 9] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (YalainUnitDb[Unit] + YalainPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float YalainMakeup = 0.73f;

	const int32 ChordIdx = YalainHarmony[StatementBar];
	const FAcYalainChord& Chord = bThreatened ? YalainDarkChords[ChordIdx] : YalainChords[ChordIdx];

	// Sparse ContrabassPizzicato foundation (yields to heavy creatures; ducks to 55% in combat).
	if (!bHeavy && Unit == 0)
	{
		const FHumanTouch Touch = GetHumanTouch(1, 0.010f, 0.06f);
		const float BassScale = bThreatened ? 0.55f : 1.0f;
		AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
			0.032f * Plan.Energy * Fade * BassScale * YalainMakeup * Touch.Lift,
			4.0f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Warm chamber RenaissanceOrgan open fifths on even bars (ducks to 55% for heavy creatures).
	if (Unit == 0 && (StatementBar % 2 == 0))
	{
		const float OrganScale = bHeavy ? 0.55f : (bThreatened ? 1.15f : 1.0f);
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Touch = GetHumanTouch(2 + Voice, 0.018f, 0.06f);
			AddVoice(ETimbre::RenaissanceOrgan, Chord.Organ[Voice],
				0.022f * Plan.Energy * Fade * OrganScale * YalainMakeup * Touch.Lift,
				11.2f * EighthSeconds(), Voice == 0 ? -0.26f : 0.26f, true, ELayer::Ambient,
				Touch.LateSeconds + Voice * 0.02f, bThreatened ? 0.30f : 0.45f);
		}
	}

	// ConcertHarp and HarpsichordLute stone-hall counterpoint.
	if (!bLastBar || bThreatened)
	{
		int32 HarpIdx = -1;
		float HarpW = 0.0f;
		if (Unit == 0) { HarpIdx = 0; HarpW = 1.00f; }
		else if (Unit == 2) { HarpIdx = 1; HarpW = 0.78f; }
		else if (Unit == 4) { HarpIdx = 2; HarpW = 0.84f; }
		else if (Unit == 5) { HarpIdx = 3; HarpW = 0.66f; }
		if (HarpIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(5, 0.008f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[HarpIdx],
				(bThreatened ? 0.048f : 0.044f) * HarpW * Level * YalainMakeup * Touch.Lift,
				4.4f * EighthSeconds(), -0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}

		if (Unit == 1 || Unit == 3 || Unit == 5)
		{
			const int32 LuteIdx = Unit / 2;
			const float LuteW = Unit == 3 ? 0.76f : Unit == 1 ? 0.66f : 0.62f;
			const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.08f);
			AddVoice(ETimbre::HarpsichordLute, Chord.Lute[LuteIdx],
				0.030f * LuteW * Level * YalainMakeup * Touch.Lift,
				2.6f * EighthSeconds(), 0.24f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else
	{
		if (Unit <= 3)
		{
			static constexpr int32 CloseHarp[4] = {0, 7, 12, 15};
			static constexpr float CloseW[4] = {0.95f, 0.82f, 0.86f, 0.72f};
			AddVoice(ETimbre::ConcertHarp, CloseHarp[Unit],
				0.044f * CloseW[Unit] * Plan.Energy * Fade * YalainMakeup, 6.0f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient);
		}
		if (Unit == 0 || Unit == 2)
		{
			AddVoice(ETimbre::HarpsichordLute, Unit == 0 ? 12 : 19,
				0.030f * (Unit == 0 ? 0.82f : 0.70f) * Plan.Energy * Fade * YalainMakeup,
				4.5f * EighthSeconds(), 0.24f, true, ELayer::Ambient);
		}
	}

	// Distant sanctuary HandChimes on phrase pillars (bars 0, 6, 11).
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 6 || StatementBar == 11))
	{
		const int32 ChimeNote = StatementBar == 0 ? 12 : StatementBar == 6 ? 17 : 24;
		AddVoice(ETimbre::HandChimes, ChimeNote,
			0.024f * Plan.Energy * Fade * YalainMakeup, 9.0f * EighthSeconds(),
			0.30f, true, ELayer::Ambient, 0.0f, 0.015f);
	}

	// Plaintive Oboe and warm low-register ConcertFlute trading Part A and Part B.
	const float LeadScale = bThreatened ? 0.86f : 1.0f;
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::ConcertFlute : ETimbre::Oboe;
		for (const FAcLandscapeNote& Note : YalainPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.06f);
				AddVoice(LeadA, YalainPitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.056f : 0.048f) * Level * LeadScale * YalainMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.30f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, Plan.bSwap ? 0.065f : 0.055f);
				break;
			}
		}
	}

	const ETimbre LeadB = (Plan.bSwap && !Plan.bInterlude) ? ETimbre::Oboe : ETimbre::ConcertFlute;
	for (const FAcLandscapeNote& Note : YalainPartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
			const float BaseGain = (Plan.bSwap && !Plan.bInterlude) ? 0.046f : (Plan.bInterlude ? 0.046f : 0.056f);
			AddVoice(LeadB, YalainPitch(Note.Semitones, bThreatened),
				BaseGain * Level * LeadScale * YalainMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.30f, 0.14f, true, ELayer::Ambient,
				Touch.LateSeconds, (Plan.bSwap && !Plan.bInterlude) ? 0.055f : 0.065f);
			break;
		}
	}

	// Partner closing harmony on bars 10-11 in full statements (distinct timbre and pitches).
	if (Plan.bFull && !Plan.bInterlude)
	{
		const TConstArrayView<FAcLandscapeNote> CloseNotes = Plan.bSwap ? MakeConstArrayView(YalainCloseHigh) : MakeConstArrayView(YalainCloseLow);
		const ETimbre Partner = Plan.bSwap ? ETimbre::ConcertFlute : ETimbre::Oboe;
		for (const FAcLandscapeNote& Note : CloseNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
				AddVoice(Partner, YalainPitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.036f : 0.034f) * Level * LeadScale * YalainMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.30f, -0.20f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.070f);
				break;
			}
		}
	}
}
