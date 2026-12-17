#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Delve's solemn catacomb and priory track, "Sunken Cloister": 4/4 at quarter = 64 in G Dorian
// (RootMidi = 55, a fourth above D), five ten-bar statements (about 188 s) plus three rest bars
// (about 11 s). Sparse, breathing RenaissanceOrgan chords on phrase downbeats (leaving open room
// breath between chords) and ConcertHarp arpeggios over a breathing Contrabass anchor, with
// expressive BigCatCello answered by clear AltoRecorder and punctuated by rare hollow LogDrum
// and distant TubularBells2 tolls. Under active threat (bThreatened) harmony switches to clean
// G-minor/open-fifth dark voicings keeping harp and organ body full; heavy creatures duck
// Contrabass to 55% and RenaissanceOrgan to 50%.

namespace
{
	struct FAcCloisterChord
	{
		int32 Bass;
		int32 Harp[4];
		int32 Organ[2];
	};

	struct FAcCloisterStatement
	{
		// Harp, breathing organ and contrabass carry Part A quietly; AltoRecorder enters Part B.
		bool bInterlude;
		// Flowing harp shimmer with BigCatCello closing echo in Part B.
		bool bFull;
		float Energy;
	};
}

// G Dorian chords relative to G3 (MIDI 55): Gm, F, C, Bb, Dm.
static constexpr FAcCloisterChord CloisterChords[] =
{
	{-12, {0, 7, 12, 15}, {0, 7}},       // Gm
	{-14, {-2, 5, 10, 14}, {-2, 5}},     // F
	{-19, {-7, 0, 5, 9}, {-7, 0}},       // C
	{-9, {-9, -2, 3, 7}, {3, 7}},        // Bb
	{-17, {-5, 2, 7, 10}, {-5, 2}}       // Dm
};

// Clean G-minor/open-fifth combat voicings (zero D-Ab tritones or low Eb-vs-D rubs).
static constexpr FAcCloisterChord CloisterDarkChords[] =
{
	{-12, {0, 7, 12, 15}, {0, 7}},       // Gm
	{-14, {-2, 5, 10, 12}, {-2, 5}},     // F5/open
	{-19, {-7, 0, 5, 8}, {-7, 0}},       // Cm
	{-12, {0, 5, 12, 15}, {0, 5}},       // Gm/C open (no low Eb-vs-D rub)
	{-12, {-5, 0, 7, 12}, {-5, 0}}       // Gm/D open (replaces Dm/Ab tritone)
};
enum : int32 { CloiGm, CloiF, CloiC, CloiBb, CloiDm };

static constexpr int32 CloisterHarmony[10] =
{
	CloiGm, CloiF, CloiC, CloiGm, CloiBb, CloiF, CloiDm, CloiGm,
	CloiC, CloiGm
};

// Expressive BigCatCello Part A melody (bars 0-5, steps 0..47), relative to G3 (55) (MIDI 60..70).
static constexpr FAcLandscapeNote CloisterCelloNotes[] =
{
	{0, 7, 3}, {3, 10, 2}, {5, 12, 3},
	{8, 10, 4}, {12, 7, 4},
	{16, 9, 3}, {19, 12, 2}, {21, 10, 3},
	{24, 7, 6},
	{32, 15, 3}, {35, 14, 2}, {37, 12, 3},
	{40, 10, 3}, {43, 7, 2}, {45, 5, 3}
};

// Clear AltoRecorder Part B answer (bars 6-9, steps 48..79), relative to G3 (55) (MIDI 67..72).
static constexpr FAcLandscapeNote CloisterRecorderNotes[] =
{
	{48, 14, 3}, {51, 17, 2}, {53, 14, 3},
	{56, 12, 4}, {60, 15, 4},
	{64, 17, 3}, {67, 14, 2}, {69, 12, 3},
	{72, 12, 7}
};

// Higher AltoRecorder closing lift on bars 8-9 in full statements (MIDI 67..74).
static constexpr FAcLandscapeNote CloisterRecorderFull[] =
{
	{48, 14, 3}, {51, 17, 2}, {53, 14, 3},
	{56, 12, 4}, {60, 15, 4},
	{64, 19, 3}, {67, 17, 2}, {69, 15, 3},
	{72, 12, 7}
};

// Warm BigCatCello closing counter-line on bars 8-9 in full statements.
static constexpr FAcLandscapeNote CloisterCelloClose[] =
{
	{64, 10, 4}, {68, 7, 4},
	{72, 7, 7}
};

// Distant TubularBells2 tolls (native roots G4 = +12, D5 = +19, 0 st stretch!).
static constexpr FAcLandscapeNote CloisterBellNotes[] =
{
	{0, 12, 6}, {32, 19, 6}, {72, 12, 7}
};

// Five ten-bar statements (about 188 s) plus three rest bars (about 11 s).
static constexpr FAcCloisterStatement CloisterPlan[] =
{
	{false, false, 0.90f},
	{false, true, 0.96f},
	{true, false, 0.78f},
	{false, true, 1.00f},
	{false, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(CloisterPlan) == AcDelveSunkenCloisterTrack.Statements);

static constexpr float CloisterUnitDb[8] = {0.0f, -2.8f, -1.6f, -2.8f, -0.9f, -2.8f, -1.7f, -3.0f};
static constexpr float CloisterPhraseDb[4] = {0.0f, -1.1f, -0.4f, -1.4f};
static constexpr float CloisterClosingFade[3] = {0.84f, 0.66f, 0.48f};

static int32 CloisterPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat lower major 6th (E -> Eb, pc 9 -> 8) and lift major 2nd (A -> Bb, pc 2 -> 3)
	// so zero Ab-vs-D tritones clash with combat drives/stingers in G minor.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	return Semitones - (PitchClass == 9 ? 1 : 0);
}

void FAcMusicRenderer::AddDelveSunkenCloister(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDelveSunkenCloisterTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcCloisterStatement& Plan = CloisterPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 9;
	const float Fade = Position.bClosing && StatementBar >= 7 ? CloisterClosingFade[StatementBar - 7] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (CloisterUnitDb[Unit] + CloisterPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float CloisterMakeup = 1.10f;

	const int32 ChordIdx = CloisterHarmony[StatementBar];
	const FAcCloisterChord& Chord = bThreatened ? CloisterDarkChords[ChordIdx] : CloisterChords[ChordIdx];

	// Breathing Contrabass anchor (holds 5.5 eighths with room breath; ducks to 55% for heavy creatures).
	if (Unit == 0)
	{
		const FHumanTouch Low = GetHumanTouch(1, 0.02f, 0.06f);
		const float BassScale = bHeavy ? 0.55f : bThreatened ? 0.72f : 1.0f;
		AddVoice(ETimbre::Contrabass, Chord.Bass,
			0.030f * Plan.Energy * Fade * BassScale * CloisterMakeup * Low.Lift,
			5.5f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Low.LateSeconds, 0.35f);
	}

	// Sparse breathing RenaissanceOrgan ONLY on even bars + bar 9 (continuous under threat; ducks 50% for heavy).
	if (Unit == 0 && (bThreatened || StatementBar % 2 == 0 || bLastBar))
	{
		const float OrganScale = bHeavy ? 0.50f : bThreatened ? 1.25f : 1.0f;
		const float OrganDur = bThreatened ? (7.5f * EighthSeconds()) : (4.5f * EighthSeconds());
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Org = GetHumanTouch(2 + Voice, 0.02f, 0.06f);
			AddVoice(ETimbre::RenaissanceOrgan, Chord.Organ[Voice],
				0.020f * Plan.Energy * Fade * OrganScale * CloisterMakeup * Org.Lift, OrganDur,
				Voice == 0 ? -0.22f : 0.22f, true, ELayer::Ambient, Org.LateSeconds, 0.30f);
		}
	}

	// Resonant ConcertHarp broken chords.
	if (!bLastBar || bThreatened)
	{
		if (Unit % 2 == 0)
		{
			static constexpr float HarpWeights[4] = {0.95f, 0.76f, 0.84f, 0.70f};
			const int32 Idx = Unit / 2;
			const FHumanTouch Touch = GetHumanTouch(5, 0.012f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[Idx],
				(bThreatened ? 0.046f : 0.042f) * HarpWeights[Idx] * Level * CloisterMakeup * Touch.Lift,
				4.5f * EighthSeconds(), 0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		else if ((Plan.bFull || bThreatened) && Unit == 5)
		{
			const FHumanTouch Touch = GetHumanTouch(6, 0.012f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, Chord.Harp[1],
				0.028f * Level * CloisterMakeup * Touch.Lift, 3.5f * EighthSeconds(),
				0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 || Unit == 1 || Unit == 2 || Unit == 4)
	{
		static constexpr int32 CloseHarp[4] = {0, 7, 12, 15};
		static constexpr float CloseW[4] = {0.95f, 0.80f, 0.84f, 0.72f};
		const int32 Idx = Unit == 4 ? 3 : Unit;
		AddVoice(ETimbre::ConcertHarp, CloseHarp[Idx],
			0.042f * CloseW[Idx] * Plan.Energy * Fade * CloisterMakeup, 6.5f * EighthSeconds(),
			0.22f, true, ELayer::Ambient);
	}

	// Expressive BigCatCello Part A (rests in interlude) and AltoRecorder Part B answer.
	const float LeadScale = bThreatened ? 0.88f : 1.0f;
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : CloisterCelloNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.012f, 0.06f);
				AddVoice(ETimbre::BigCatCello, CloisterPitch(Note.Semitones, bThreatened),
					0.048f * Level * LeadScale * CloisterMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.30f, -0.16f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.090f);
				break;
			}
		}
	}

	const TConstArrayView<FAcLandscapeNote> RecSeq = Plan.bFull
		? TConstArrayView<FAcLandscapeNote>(CloisterRecorderFull)
		: TConstArrayView<FAcLandscapeNote>(CloisterRecorderNotes);
	for (const FAcLandscapeNote& Note : RecSeq)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.012f, 0.06f);
			AddVoice(ETimbre::AltoRecorder, CloisterPitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.036f : 0.042f) * Level * LeadScale * CloisterMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.25f, 0.18f, true, ELayer::Ambient,
				Touch.LateSeconds, 0.055f);
			break;
		}
	}

	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : CloisterCelloClose)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
				AddVoice(ETimbre::BigCatCello, CloisterPitch(Note.Semitones, bThreatened),
					0.034f * Level * LeadScale * CloisterMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.28f, -0.18f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.090f);
				break;
			}
		}
	}

	// Rare hollow LogDrum accents and distant TubularBells2 tolls (native G4/D5 roots).
	const float AccentScale = bThreatened ? 0.45f : 1.0f;
	if ((StatementBar == 0 && Unit == 0) || (StatementBar == 4 && Unit == 0)
		|| (StatementBar == 7 && Unit == 4) || (StatementBar == 9 && Unit == 0))
	{
		const float LogW = StatementBar == 4 ? 0.78f : StatementBar == 7 ? 0.56f : 0.70f;
		AddVoice(ETimbre::LogDrum, 0,
			0.022f * LogW * Plan.Energy * Fade * AccentScale * CloisterMakeup, 0.75f,
			-0.26f, false, ELayer::Ambient);
	}
	for (const FAcLandscapeNote& Note : CloisterBellNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(10, 0.012f, 0.08f);
			AddVoice(ETimbre::TubularBells2, Note.Semitones,
				0.018f * Plan.Energy * Fade * CloisterMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.90f, 0.36f, true, ELayer::Ambient, Touch.LateSeconds);
			break;
		}
	}
}
