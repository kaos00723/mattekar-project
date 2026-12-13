#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Cavern's grounded subterranean trek, "Deep chasm": 4/4 at quarter = 96 in D Aeolian
// (RootMidi = 50), four sixteen-bar statements (160 s) plus four rest bars (10 s). Detached
// ContrabassPizzicato, gritty CelloSpiccatoSoft pulse, FolkHarpLow cave plucks and Part B
// hollow ViolaSection fifths under deep earthen OldTrombone, hollow low BassRecorder, sparse
// low Hang pings and resonant GiantHandDrum, FrameDrumSmall, LogDrum and SlitDrum percussion.
// Heavy creatures clear ContrabassPizzicato, FolkHarpLow and GiantHandDrum; active threat
// (bThreatened) lowers E -> Eb and B -> Bb (D Phrygian) and steps ambient drums back.

namespace
{
	struct FAcChasmChord
	{
		int32 Bass;
		int32 Spic[2];
		int32 FolkHarp;
		int32 Violas[2];
		int32 Hang;
	};

	struct FAcChasmStatement
	{
		// Quiet subterranean passage: pizzicato bass, folk harp, light frame drum and bass recorder.
		bool bInterlude;
		// Full cavern expedition: ViolaSection swells join Part A bars 4-7 and BassRecorder lifts.
		bool bFull;
		float Energy;
	};
}

// Dark D Aeolian chords relative to D3 (MIDI 50): Dm, Gm, Bb, C, F, Am.
static constexpr FAcChasmChord ChasmChords[] =
{
	{-12, {-12, -5}, -12, {0, 7}, 12},     // Dm
	{-7, {-7, 0}, -7, {0, 5}, 17},         // Gm
	{-16, {-4, -9}, -4, {0, 8}, 15},       // Bb
	{-14, {-2, -7}, -10, {-2, 5}, 12},     // C (FolkHarpLow root 40 = -10)
	{-9, {-9, -2}, -9, {3, 7}, 15},        // F
	{-5, {-5, -2}, -5, {2, 7}, 17}         // Am
};
enum : int32 { ChasmDm, ChasmGm, ChasmBb, ChasmC, ChasmF, ChasmAm };

static constexpr int32 ChasmHarmony[16] =
{
	ChasmDm, ChasmDm, ChasmGm, ChasmDm, ChasmBb, ChasmC, ChasmGm, ChasmDm,
	ChasmGm, ChasmF, ChasmC, ChasmDm, ChasmBb, ChasmGm, ChasmAm, ChasmDm
};

// Part A deep earthen OldTrombone subterranean expedition theme (bars 0-7 and closing 14-15).
static constexpr FAcLandscapeNote ChasmTromboneNotes[] =
{
	{0, 0, 2}, {2, 3, 2}, {4, 7, 4},
	{8, 5, 3}, {11, 3, 2}, {13, 0, 3},
	{16, 5, 2}, {18, 8, 3}, {21, 7, 1}, {22, 5, 2},
	{24, 0, 6},
	{32, 8, 3}, {35, 7, 2}, {37, 3, 3},
	{40, 5, 3}, {43, 2, 2}, {45, 5, 3},
	{48, 8, 2}, {50, 5, 2}, {52, 3, 2}, {54, 2, 2},
	{56, 0, 6},
	{112, 7, 3}, {115, 5, 2}, {117, 2, 3},
	{120, 0, 7}
};

// Part B hollow earthy BassRecorder cavern call-and-response (bars 8-13).
static constexpr FAcLandscapeNote ChasmRecorderNotes[] =
{
	{64, 12, 3}, {67, 17, 2}, {69, 15, 3},
	{72, 15, 3}, {75, 10, 2}, {77, 12, 3},
	{80, 10, 3}, {83, 14, 2}, {85, 17, 3},
	{88, 12, 6},
	{96, 15, 3}, {99, 12, 2}, {101, 10, 3},
	{104, 12, 3}, {107, 8, 2}, {109, 5, 3}
};

// Full-statement BassRecorder variation climbing to G4 -> A4 -> G4 -> F4 on bars 8-9.
static constexpr FAcLandscapeNote ChasmRecorderFull[] =
{
	{64, 17, 3}, {67, 19, 2}, {69, 17, 3},
	{72, 15, 3}, {75, 12, 2}, {77, 15, 3},
	{80, 14, 3}, {83, 17, 2}, {85, 15, 3},
	{88, 12, 6},
	{96, 15, 3}, {99, 12, 2}, {101, 10, 3},
	{104, 12, 3}, {107, 8, 2}, {109, 5, 3}
};

// Four sixteen-bar statements (160 s) plus four rest bars (10 s).
static constexpr FAcChasmStatement ChasmPlan[] =
{
	{false, false, 0.92f},
	{true, false, 0.80f},
	{false, true, 1.00f},
	{false, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(ChasmPlan) == AcCavernDeepChasmTrack.Statements);

static constexpr float ChasmUnitDb[8] = {0.0f, -2.4f, -1.1f, -2.3f, -0.5f, -2.5f, -1.0f, -2.2f};
static constexpr float ChasmPhraseDb[4] = {0.0f, -1.2f, -0.5f, -1.6f};
static constexpr float ChasmClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

void FAcMusicRenderer::AddCavernDeepChasm(uint64 Bar, int32 Eighth)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcCavernDeepChasmTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcChasmStatement& Plan = ChasmPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Eighth;
	const bool bLastBar = Position.bClosing && StatementBar == AcCavernDeepChasmTrack.StatementBars - 1;
	const float Fade = Position.bClosing && StatementBar >= 12 ? ChasmClosingFade[StatementBar - 12] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (ChasmUnitDb[Eighth] + ChasmPhraseDb[StatementBar % 4]) / 20.0f);
	constexpr float ChasmMakeup = 1.24f;
	const float Level = ChasmMakeup * Plan.Energy * Fade * Shape;
	const float BarSeconds = EighthsPerBar * EighthSeconds();
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float ThreatPercScale = bThreatened ? 0.55f : 1.0f;
	const FAcChasmChord& Chord = ChasmChords[ChasmHarmony[StatementBar]];

	// 1. Detached ContrabassPizzicato downbeat bass + phrase-end fifth pickups.
	if (!bHeavy)
	{
		const bool bPickup = !bLastBar && !Plan.bInterlude
			&& (StatementBar == 3 || StatementBar == 7 || StatementBar == 11 || StatementBar == 14) && Eighth == 6;
		if (Eighth == 0 || bPickup)
		{
			const int32 Pitch = bPickup ? (Chord.Bass + (Chord.Bass <= -9 ? 7 : -5)) : Chord.Bass;
			const FHumanTouch Touch = GetHumanTouch(1, 0.006f, 0.08f);
			AddVoice(ETimbre::ContrabassPizzicato, AcLandscapeDarkPitch(Pitch, bThreatened),
				(bPickup ? 0.025f : 0.040f) * Level * Touch.Lift, 2.3f * EighthSeconds(),
				0.04f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// 2. Gritty subterranean CelloSpiccatoSoft pulse (thins to half-notes in interlude or under threat).
	if (!bLastBar)
	{
		const bool bPlaySpic = (Plan.bInterlude || bThreatened) ? (Eighth == 0 || Eighth == 4)
			: (Eighth == 0 || Eighth == 2 || Eighth == 4 || Eighth == 6);
		if (bPlaySpic)
		{
			const int32 Tone = (Eighth == 2 || Eighth == 6) ? Chord.Spic[1] : Chord.Spic[0];
			const float Weight = Eighth == 0 ? 0.95f : Eighth == 4 ? 0.86f : Eighth == 6 ? 0.72f : 0.68f;
			const FHumanTouch Touch = GetHumanTouch(2, 0.008f, 0.09f);
			AddVoice(ETimbre::CelloSpiccatoSoft, AcLandscapeDarkPitch(Tone, bThreatened),
				0.032f * Weight * Level * Touch.Lift, 1.25f * EighthSeconds(),
				-0.26f + 0.08f * (Eighth % 2), true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// 3. Deep FolkHarpLow resonant cave plucks on downbeats (yields to heavy creatures).
	if (!bHeavy && Eighth == 0)
	{
		const FHumanTouch Touch = GetHumanTouch(3, 0.008f, 0.09f);
		AddVoice(ETimbre::FolkHarpLow, AcLandscapeDarkPitch(Chord.FolkHarp, bThreatened),
			0.026f * Level * Touch.Lift, 4.0f * EighthSeconds(), 0.24f, true,
			ELayer::Ambient, Touch.LateSeconds, 0.008f);
	}

	// 4. Hollow dark ViolaSection fifth swells in Part B (and Part A bars 4-7 on full statement).
	const bool bSwellBar = !Plan.bInterlude && Eighth == 0
		&& ((Plan.bFull && StatementBar >= 4 && StatementBar <= 7) || StatementBar >= 8);
	if (bSwellBar)
	{
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Touch = GetHumanTouch(4 + Voice, 0.02f, 0.07f);
			AddVoice(ETimbre::ViolaSection, AcLandscapeDarkPitch(Chord.Violas[Voice], bThreatened),
				0.020f * ChasmMakeup * Plan.Energy * Fade * Touch.Lift, BarSeconds + 0.20f,
				Voice == 0 ? -0.32f : 0.32f, true, ELayer::Ambient, Touch.LateSeconds + 0.02f * Voice, 0.25f);
		}
	}

	// 5. Part A deep earthen OldTrombone expedition theme + closing resolution (rests bars 0-7 in interlude).
	if (!Plan.bInterlude || Step >= 112)
	{
		for (const FAcLandscapeNote& Note : ChasmTromboneNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.08f);
				AddVoice(ETimbre::OldTrombone, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
					0.064f * Level * Touch.Lift, Note.Eighths * EighthSeconds() + 0.18f, -0.14f, true,
					ELayer::Ambient, Touch.LateSeconds, 0.04f);
				break;
			}
		}
	}

	// 6. Part B hollow earthy BassRecorder cavern answer (also sings quietly in interlude's Part B).
	const TConstArrayView<FAcLandscapeNote> RecView = Plan.bFull
		? MakeArrayView(ChasmRecorderFull) : MakeArrayView(ChasmRecorderNotes);
	for (const FAcLandscapeNote& Note : RecView)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.08f);
			AddVoice(ETimbre::BassRecorder, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.044f : 0.052f) * Level * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.18f, 0.20f, true,
				ELayer::Ambient, Touch.LateSeconds, 0.04f);
			break;
		}
	}

	// 7. Sparse low Hang stone pings on odd bars (zero stretch).
	if ((StatementBar % 2 == 1 && !bLastBar && Eighth == 4) || (bLastBar && Eighth == 0))
	{
		const int32 HangTone = StatementBar == 3 ? 7 : Chord.Hang;
		const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.09f);
		AddVoice(ETimbre::Hang, AcLandscapeDarkPitch(HangTone, bThreatened),
			0.020f * Level * Touch.Lift, (bLastBar ? 5.2f : 3.0f) * EighthSeconds(),
			0.34f, true, ELayer::Ambient, Touch.LateSeconds, 0.012f);
	}

	// 8. Deep cavernous earth/wood percussion: GiantHandDrum, FrameDrumSmall, LogDrum, SlitDrum.
	if (bLastBar)
	{
		if (Eighth == 0)
		{
			AddVoice(ETimbre::FrameDrumSmall, 0, 0.030f * Level * ThreatPercScale, 0.40f, -0.18f, false, ELayer::Ambient);
			if (!bHeavy)
			{
				AddVoice(ETimbre::GiantHandDrum, 0, 0.034f * Level * ThreatPercScale, 0.60f, -0.06f, false, ELayer::Ambient);
			}
		}
		return;
	}
	if (!Plan.bInterlude && !bHeavy && StatementBar % 2 == 0 && Eighth == 0)
	{
		const FHumanTouch Hit = GetHumanTouch(9, 0.006f, 0.10f);
		AddVoice(ETimbre::GiantHandDrum, 0, 0.036f * Level * ThreatPercScale * Hit.Lift,
			0.60f, -0.06f, false, ELayer::Ambient, Hit.LateSeconds, 0.0f, FAcMusicPitchWobble{}, 0.8f);
	}
	const bool bFrameHit = Plan.bInterlude ? (Eighth == 0)
		: (Eighth == 0 || Eighth == 3 || Eighth == 4 || Eighth == 6);
	if (bFrameHit)
	{
		const float Weight = Eighth == 0 ? 0.90f : Eighth == 4 ? 0.78f : Eighth == 6 ? 0.50f : 0.48f;
		const FHumanTouch Hit = GetHumanTouch(10, 0.007f, 0.12f);
		AddVoice(ETimbre::FrameDrumSmall, 0,
			(Plan.bInterlude ? 0.018f : 0.030f) * Weight * Level * ThreatPercScale * Hit.Lift,
			0.40f, -0.18f, false, ELayer::Ambient, Hit.LateSeconds, 0.0f, FAcMusicPitchWobble{}, 0.8f);
	}
	if (!Plan.bInterlude && ((StatementBar % 2 == 0 && Eighth == 2)
		|| ((StatementBar == 3 || StatementBar == 7 || StatementBar == 11 || StatementBar == 14) && Eighth == 7)))
	{
		const FHumanTouch Hit = GetHumanTouch(11, 0.007f, 0.12f);
		AddVoice(ETimbre::LogDrum, 0, (Eighth == 2 ? 0.022f : 0.018f) * Level * ThreatPercScale * Hit.Lift,
			0.28f, 0.30f, false, ELayer::Ambient, Hit.LateSeconds, 0.0f, FAcMusicPitchWobble{}, 0.8f);
	}
	if (!Plan.bInterlude && StatementBar % 2 == 1 && Eighth == 5)
	{
		const FHumanTouch Hit = GetHumanTouch(12, 0.007f, 0.12f);
		AddVoice(ETimbre::SlitDrum, 0, 0.018f * Level * ThreatPercScale * Hit.Lift,
			0.26f, -0.28f, false, ELayer::Ambient, Hit.LateSeconds, 0.0f, FAcMusicPitchWobble{}, 0.8f);
	}
}
