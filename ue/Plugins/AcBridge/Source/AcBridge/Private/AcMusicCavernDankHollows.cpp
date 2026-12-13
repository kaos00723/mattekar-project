#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Cavern's deep, wet subterranean track, "Dank hollows": 4/4 at quarter = 74 in D Aeolian
// (RootMidi = 50), four twelve-bar statements (about 156 s) plus three rest bars (about 10 s).
// Dark woody ClarinetChalumeau and solo Bassoon (Reed) echoes over Contrabass, subtle Didgeridoo
// earth-breath, muffled OsirisPianoPedal stone drops, sparse low Hang water pings, distant
// MutedHorn, soft OceanDrum, LogDrum and ConcertGong depth. Heavy creatures duck Contrabass to
// 55% gain and omit Didgeridoo and ConcertGong; active threat (bThreatened) lowers E -> Eb and
// B -> Bb (D Phrygian) and steps ambient percussion back for the danger drive.

namespace
{
	struct FAcDankChord
	{
		int32 Bass;
		int32 Pedal[3];
		int32 Hang;
	};

	struct FAcDankStatement
	{
		// Still wet chamber: OsirisPianoPedal, Hang drips and bassoon alone; clarinet & drums thin/rest.
		bool bInterlude;
		// Full subterranean depth: Didgeridoo earth-breath and lifted Bassoon answer.
		bool bFull;
		float Energy;
	};
}

// Dark D Aeolian chords relative to D3 (MIDI 50): Dm, Gm, Bb, C, Am.
static constexpr FAcDankChord DankChords[] =
{
	{-12, {-12, -5, 0}, 12},    // Dm
	{-7, {-7, -4, 0}, 17},      // Gm
	{-16, {-16, -9, -4}, 15},   // Bb
	{-14, {-14, -7, -2}, 17},   // C
	{-5, {-5, -2, 2}, 19}       // Am
};
enum : int32 { DankDm, DankGm, DankBb, DankC, DankAm };

static constexpr int32 DankHarmony[12] =
{
	DankDm, DankDm, DankGm, DankDm,
	DankBb, DankC, DankGm, DankDm,
	DankGm, DankBb, DankAm, DankDm
};

// Dark woody ClarinetChalumeau creeping through damp tunnels (bars 0-3 and 8-11).
static constexpr FAcLandscapeNote DankChalumeauNotes[] =
{
	{0, 0, 3}, {3, 3, 2}, {5, 7, 3},
	{8, 5, 3}, {11, 3, 2}, {13, 0, 3},
	{16, 5, 3}, {19, 8, 2}, {21, 7, 3},
	{24, 0, 6},
	{64, 8, 3}, {67, 5, 2}, {69, 7, 3},
	{72, 8, 3}, {75, 3, 2}, {77, 5, 3},
	{80, 7, 3}, {83, 5, 2}, {85, 2, 3},
	{88, 0, 7}
};

// Deep solo Bassoon (Reed) subterranean answer (bars 4-7 and dark unison close bar 11).
static constexpr FAcLandscapeNote DankBassoonNotes[] =
{
	{32, 8, 3}, {35, 12, 2}, {37, 10, 3},
	{40, 10, 3}, {43, 5, 2}, {45, 7, 3},
	{48, 5, 3}, {51, 8, 2}, {53, 5, 3},
	{56, 0, 6},
	{88, 0, 7}
};

// Full-statement Bassoon variation climbing to D4 -> C4 -> G3 in bars 4-5.
static constexpr FAcLandscapeNote DankBassoonFull[] =
{
	{32, 12, 3}, {35, 10, 2}, {37, 8, 3},
	{40, 7, 3}, {43, 10, 2}, {45, 7, 3},
	{48, 5, 3}, {51, 8, 2}, {53, 5, 3},
	{56, 0, 6},
	{88, 0, 7}
};

// Distant MutedHorn deep chamber calls (bars 3, 7, 10-11).
static constexpr FAcLandscapeNote DankHornNotes[] =
{
	{28, 3, 4},
	{60, 10, 4},
	{84, 3, 4}, {88, 0, 6}
};

// Four twelve-bar statements (~156 s) plus three rest bars (~10 s).
static constexpr FAcDankStatement DankPlan[] =
{
	{false, false, 0.90f},
	{true, false, 0.80f},
	{false, true, 1.00f},
	{false, false, 0.86f}
};
static_assert(UE_ARRAY_COUNT(DankPlan) == AcCavernDankHollowsTrack.Statements);

static constexpr float DankUnitDb[8] = {0.0f, -2.5f, -1.3f, -2.6f, -0.7f, -2.5f, -1.4f, -2.7f};
static constexpr float DankPhraseDb[4] = {0.0f, -1.0f, -0.4f, -1.4f};
static constexpr float DankClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

void FAcMusicRenderer::AddCavernDankHollows(uint64 Bar, int32 Eighth)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcCavernDankHollowsTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcDankStatement& Plan = DankPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Eighth;
	const bool bLastBar = Position.bClosing && StatementBar == AcCavernDankHollowsTrack.StatementBars - 1;
	const float Fade = Position.bClosing && StatementBar >= 8 ? DankClosingFade[StatementBar - 8] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (DankUnitDb[Eighth] + DankPhraseDb[StatementBar % 4]) / 20.0f);
	constexpr float DankMakeup = 1.11f;
	const float Level = DankMakeup * Plan.Energy * Fade * Shape;
	const float BarSeconds = EighthsPerBar * EighthSeconds();
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float ThreatPercScale = bThreatened ? 0.55f : 1.0f;
	const FAcDankChord& Chord = DankChords[DankHarmony[StatementBar]];

	// 1. Deep subterranean Contrabass + subtle Didgeridoo earth-breath on tonic pillars.
	if (Eighth == 0)
	{
		const float BassScale = bHeavy ? 0.55f : 1.0f;
		const FHumanTouch BassTouch = GetHumanTouch(1, 0.02f, 0.06f);
		AddVoice(ETimbre::Contrabass, AcLandscapeDarkPitch(Chord.Bass, bThreatened),
			0.032f * BassScale * DankMakeup * Plan.Energy * Fade * BassTouch.Lift, BarSeconds + 0.42f,
			-0.14f, true, ELayer::Ambient, BassTouch.LateSeconds, Position.PieceBar == 0 ? 0.85f : 0.32f);
		if (!bHeavy && !Plan.bInterlude && (StatementBar == 0 || StatementBar == 3 || StatementBar == 7 || StatementBar == 11))
		{
			const FHumanTouch DidgeTouch = GetHumanTouch(2, 0.03f, 0.07f);
			AddVoice(ETimbre::Didgeridoo, -12, (Plan.bFull ? 0.022f : 0.018f) * DankMakeup * Plan.Energy * Fade * DidgeTouch.Lift,
				BarSeconds * 1.10f, 0.0f, true, ELayer::Ambient, DidgeTouch.LateSeconds, 0.70f);
		}
	}

	// 2. Dark muffled OsirisPianoPedal stone drops (units 0, 3, 5; closing bar 0, 2, 4).
	const bool bPedalStep = bLastBar ? (Eighth == 0 || Eighth == 2 || Eighth == 4)
		: (Eighth == 0 || Eighth == 3 || Eighth == 5);
	if (bPedalStep)
	{
		const int32 ToneIdx = Eighth == 0 ? 0 : (Eighth == 2 || Eighth == 3) ? 1 : 2;
		const float Weight = ToneIdx == 0 ? 1.0f : ToneIdx == 1 ? 0.68f : 0.74f;
		const FHumanTouch Touch = GetHumanTouch(3, 0.012f, 0.10f);
		AddVoice(ETimbre::OsirisPianoPedal, AcLandscapeDarkPitch(Chord.Pedal[ToneIdx], bThreatened),
			0.032f * Weight * Level * Touch.Lift, 3.8f * EighthSeconds(),
			-0.24f + 0.14f * ToneIdx, true, ELayer::Ambient, Touch.LateSeconds, 0.012f);
	}

	// 3. Sparse low Hang water-drip pings echoing off wet limestone.
	const bool bHangStep = bLastBar ? (Eighth == 2) : (StatementBar % 2 == 0 ? Eighth == 4 : Eighth == 6);
	if (bHangStep)
	{
		const int32 HangTone = StatementBar == 1 ? 7 : StatementBar == 6 ? 20 : Chord.Hang;
		const FHumanTouch Touch = GetHumanTouch(4, 0.012f, 0.09f);
		AddVoice(ETimbre::Hang, AcLandscapeDarkPitch(HangTone, bThreatened),
			0.024f * Level * Touch.Lift, (bLastBar ? 5.5f : 3.8f) * EighthSeconds(),
			0.32f, true, ELayer::Ambient, Touch.LateSeconds, 0.012f);
	}

	// 4. Dark woody ClarinetChalumeau creeping through damp tunnels (bars 0-3 and 8-11; rests in interlude).
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : DankChalumeauNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(5, 0.012f, 0.08f);
				AddVoice(ETimbre::ClarinetChalumeau, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
					0.048f * Level * Touch.Lift, Note.Eighths * EighthSeconds() + 0.22f, -0.14f, true,
					ELayer::Ambient, Touch.LateSeconds, 0.055f);
				break;
			}
		}
	}

	// 5. Deep solo Bassoon (Reed) subterranean answer (bars 4-7 and dark close; carries quiet motif in interlude).
	const TConstArrayView<FAcLandscapeNote> BsnView = Plan.bFull
		? MakeArrayView(DankBassoonFull) : MakeArrayView(DankBassoonNotes);
	for (const FAcLandscapeNote& Note : BsnView)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(6, 0.012f, 0.08f);
			AddVoice(ETimbre::Reed, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.040f : 0.046f) * Level * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.22f, 0.18f, true,
				ELayer::Ambient, Touch.LateSeconds, 0.045f);
			break;
		}
	}

	// 6. Distant MutedHorn deep chamber calls (rests in the still interlude except closing sigh).
	for (const FAcLandscapeNote& Note : DankHornNotes)
	{
		if (Note.Step == Step && (!Plan.bInterlude || Step >= 84))
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.018f, 0.08f);
			AddVoice(ETimbre::MutedHorn, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
				0.026f * DankMakeup * Plan.Energy * Fade * Touch.Lift, Note.Eighths * EighthSeconds() + 0.30f,
				0.36f, true, ELayer::Ambient, Touch.LateSeconds, 0.16f);
			break;
		}
	}

	// 7. Damp underground stone/air depth: LogDrum, subtle OceanDrum breath, distant ConcertGong.
	if (!Plan.bInterlude && ((StatementBar % 2 == 0 && Eighth == 0) || (StatementBar % 2 == 1 && !bLastBar && Eighth == 5)))
	{
		const FHumanTouch Hit = GetHumanTouch(8, 0.008f, 0.12f);
		AddVoice(ETimbre::LogDrum, 0, (Eighth == 0 ? 0.024f : 0.016f) * Level * ThreatPercScale * Hit.Lift,
			0.32f, -0.26f, false, ELayer::Ambient, Hit.LateSeconds, 0.0f, FAcMusicPitchWobble{}, 0.8f);
	}
	if (Eighth == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 8))
	{
		AddVoice(ETimbre::OceanDrum, 0, 0.015f * DankMakeup * Plan.Energy * Fade * ThreatPercScale, 3.0f,
			0.0f, false, ELayer::Ambient, 0.0f, 0.45f, FAcMusicPitchWobble{}, 0.85f);
	}
	if (!bHeavy && !Plan.bInterlude && Eighth == 0 && (StatementBar == 0 || StatementBar == 8))
	{
		AddVoice(ETimbre::ConcertGong, 0, 0.022f * DankMakeup * Plan.Energy * Fade * ThreatPercScale, 4.2f,
			0.10f, false, ELayer::Ambient, 0.0f, 0.35f, FAcMusicPitchWobble{}, 0.9f);
	}
}
