#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Cavern's calm crystal-cave track, "Crystal grotto": 4/4 at quarter = 66 in D Dorian
// (RootMidi = 50), five ten-bar statements (about 182 s) plus three rest bars (about 11 s).
// Soft-mallet Vibraphone and zero-stretch StruckGlass refractions over warm Bowed cello,
// Contrabass and ViolaSection hollow fifths, ConcertHarp reflections, breathy ConcertFlute
// cavern answers and distant HandChimes pillar rings. No drums; heavy creatures duck the low
// contrabass bed to 55% gain, and active threat (bThreatened) lowers E -> Eb and B -> Bb
// (D Phrygian).

namespace
{
	struct FAcCrystalChord
	{
		int32 Bass;
		int32 Cello;
		int32 Violas[2];
		int32 Harp[4];
	};

	struct FAcCrystalStatement
	{
		// Quiet crystal chamber: harp, vibraphone and struck glass carry the hall; flute rests.
		bool bInterlude;
		// Flowing harp and lifted ConcertFlute cavern answer on fuller statements.
		bool bFull;
		float Energy;
	};
}

// D Dorian chords relative to D3 (MIDI 50): Dm, G, C, Am, F.
static constexpr FAcCrystalChord CrystalChords[] =
{
	{-12, 0, {0, 7}, {0, 7, 12, 19}},      // Dm
	{-7, 0, {0, 5}, {5, 9, 12, 17}},       // G
	{-14, -2, {-2, 5}, {-2, 5, 10, 14}},   // C
	{-5, 2, {2, 7}, {-5, 2, 7, 14}},       // Am
	{-9, 3, {3, 7}, {3, 7, 10, 15}}        // F
};
enum : int32 { CrystalDm, CrystalG, CrystalC, CrystalAm, CrystalF };

static constexpr int32 CrystalHarmony[10] =
{
	CrystalDm, CrystalG, CrystalC, CrystalDm,
	CrystalAm, CrystalG, CrystalF, CrystalDm,
	CrystalG, CrystalDm
};

// Warm soft-mallet Vibraphone glowing melody (bars 0-3, steps 0..31, and return bars 8-9, steps 64..79).
static constexpr FAcLandscapeNote CrystalVibeNotes[] =
{
	{0, 12, 3}, {3, 19, 2}, {5, 17, 3},
	{8, 21, 3}, {11, 17, 2}, {13, 12, 3},
	{16, 14, 3}, {19, 17, 2}, {21, 22, 3},
	{24, 19, 6},
	{64, 21, 3}, {67, 24, 2}, {69, 17, 3},
	{72, 12, 7}
};

// Pure zero-stretch StruckGlass crystal refractions across the chamber (D5..D6 native roots).
static constexpr FAcLandscapeNote CrystalGlassNotes[] =
{
	{5, 31, 3},
	{11, 29, 2}, {13, 24, 3},
	{21, 34, 3},
	{26, 31, 2}, {28, 26, 2}, {30, 24, 2},
	{36, 31, 2}, {38, 26, 2},
	{44, 29, 2}, {46, 24, 2},
	{52, 27, 2}, {54, 31, 2},
	{58, 29, 2}, {60, 26, 2}, {62, 24, 2},
	{64, 29, 2}, {67, 36, 2}, {69, 31, 3},
	{72, 24, 6}, {76, 36, 4}
};

// Breathy ConcertFlute cavern air answering in bars 4-7 and warm echo on bar 9.
static constexpr FAcLandscapeNote CrystalFluteNotes[] =
{
	{32, 22, 3}, {35, 26, 2}, {37, 24, 3},
	{40, 21, 3}, {43, 24, 2}, {45, 22, 3},
	{48, 19, 3}, {51, 22, 2}, {53, 19, 3},
	{56, 24, 6},
	{72, 24, 6}
};

// Full-statement flute variation climbing to G5 -> E5 -> D5 in bars 4-5.
static constexpr FAcLandscapeNote CrystalFluteFull[] =
{
	{32, 24, 3}, {35, 29, 2}, {37, 26, 3},
	{40, 24, 3}, {43, 21, 2}, {45, 22, 3},
	{48, 19, 3}, {51, 22, 2}, {53, 19, 3},
	{56, 24, 6},
	{72, 24, 6}
};

// Five ten-bar statements (~182 s) plus three rest bars (~11 s).
static constexpr FAcCrystalStatement CrystalPlan[] =
{
	{false, false, 0.88f},
	{false, true, 0.94f},
	{true, false, 0.80f},
	{false, true, 1.00f},
	{false, false, 0.86f}
};
static_assert(UE_ARRAY_COUNT(CrystalPlan) == AcCavernCrystalGrottoTrack.Statements);

static constexpr float CrystalUnitDb[8] = {0.0f, -2.5f, -1.2f, -2.6f, -0.7f, -2.5f, -1.3f, -2.6f};
static constexpr float CrystalPhraseDb[4] = {0.0f, -1.0f, -0.5f, -1.4f};
static constexpr float CrystalClosingFade[3] = {0.84f, 0.66f, 0.48f};

void FAcMusicRenderer::AddCavernCrystalGrotto(uint64 Bar, int32 Eighth)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcCavernCrystalGrottoTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcCrystalStatement& Plan = CrystalPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Eighth;
	const bool bLastBar = Position.bClosing && StatementBar == AcCavernCrystalGrottoTrack.StatementBars - 1;
	const float Fade = Position.bClosing && StatementBar >= 7 ? CrystalClosingFade[StatementBar - 7] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (CrystalUnitDb[Eighth] + CrystalPhraseDb[StatementBar % 4]) / 20.0f);
	constexpr float CrystalMakeup = 1.00f;
	const float Level = CrystalMakeup * Plan.Energy * Fade * Shape;
	const float BarSeconds = EighthsPerBar * EighthSeconds();
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const FAcCrystalChord& Chord = CrystalChords[CrystalHarmony[StatementBar]];

	// 1. Deep subterranean Contrabass + warm Bowed cello + hollow ViolaSection fifths.
	if (Eighth == 0)
	{
		const float BassScale = bHeavy ? 0.55f : 1.0f;
		const FHumanTouch BassTouch = GetHumanTouch(1, 0.02f, 0.06f);
		AddVoice(ETimbre::Contrabass, AcLandscapeDarkPitch(Chord.Bass, bThreatened),
			0.026f * BassScale * CrystalMakeup * Plan.Energy * Fade * BassTouch.Lift, BarSeconds + 0.42f,
			-0.14f, true, ELayer::Ambient, BassTouch.LateSeconds, Position.PieceBar == 0 ? 0.85f : 0.35f);
		const FHumanTouch CelloTouch = GetHumanTouch(2, 0.025f, 0.07f);
		AddVoice(ETimbre::Bowed, AcLandscapeDarkPitch(Chord.Cello, bThreatened),
			0.022f * CrystalMakeup * Plan.Energy * Fade * CelloTouch.Lift, BarSeconds + 0.35f,
			0.16f, true, ELayer::Ambient, CelloTouch.LateSeconds + 0.03f, 0.45f);
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Touch = GetHumanTouch(3 + Voice, 0.03f, 0.07f);
			AddVoice(ETimbre::ViolaSection, AcLandscapeDarkPitch(Chord.Violas[Voice], bThreatened),
				0.018f * CrystalMakeup * Plan.Energy * Fade * Touch.Lift, BarSeconds + 0.35f,
				Voice == 0 ? -0.34f : 0.30f, true, ELayer::Ambient, Touch.LateSeconds + 0.04f * Voice, 0.42f);
		}
	}

	// 2. ConcertHarp crystalline light-refraction arpeggios.
	const bool bHarpStep = bLastBar ? (Eighth == 0 || Eighth == 2 || Eighth == 4)
		: (Eighth == 0 || Eighth == 2 || Eighth == 4 || Eighth == 6
			|| (!Plan.bInterlude && (Eighth == 3 || (Plan.bFull && Eighth == 7))));
	if (bHarpStep)
	{
		const int32 HarpIdx = Eighth == 0 ? 0 : Eighth == 2 ? 1 : Eighth == 4 ? 3 : 2;
		const float Weight = Eighth == 0 ? 1.0f : Eighth == 4 ? 0.84f : Eighth == 2 ? 0.72f : 0.62f;
		const FHumanTouch Touch = GetHumanTouch(5, 0.012f, 0.10f);
		AddVoice(ETimbre::ConcertHarp, AcLandscapeDarkPitch(Chord.Harp[HarpIdx], bThreatened),
			0.026f * Weight * Level * Touch.Lift, (bLastBar ? 5.2f : 3.6f) * EighthSeconds(),
			-0.26f + 0.06f * (HarpIdx % 2), true, ELayer::Ambient, Touch.LateSeconds);
	}

	// 3. Warm soft-mallet Vibraphone glowing melody (bars 0-3 and 8-9).
	for (const FAcLandscapeNote& Note : CrystalVibeNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.08f);
			AddVoice(ETimbre::Vibraphone, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
				0.044f * Level * Touch.Lift, Note.Eighths * EighthSeconds() + 0.85f, -0.14f, true,
				ELayer::Ambient, Touch.LateSeconds, 0.015f);
			break;
		}
	}

	// 4. Zero-stretch StruckGlass crystal refractions.
	for (const FAcLandscapeNote& Note : CrystalGlassNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.09f);
			AddVoice(ETimbre::StruckGlass, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.105f : 0.088f) * Level * Touch.Lift,
				Note.Eighths * EighthSeconds() + 1.0f, 0.28f, true, ELayer::Ambient, Touch.LateSeconds, 0.008f);
			break;
		}
	}

	// 5. Breathy ConcertFlute cavern air answering in bars 4-7 (rests in the still interlude).
	if (!Plan.bInterlude)
	{
		const TConstArrayView<FAcLandscapeNote> FluteView = Plan.bFull
			? MakeArrayView(CrystalFluteFull) : MakeArrayView(CrystalFluteNotes);
		for (const FAcLandscapeNote& Note : FluteView)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.012f, 0.08f);
				AddVoice(ETimbre::ConcertFlute, AcLandscapeDarkPitch(Note.Semitones, bThreatened),
					0.042f * Level * Touch.Lift, Note.Eighths * EighthSeconds() + 0.24f, -0.10f, true,
					ELayer::Ambient, Touch.LateSeconds, 0.055f);
				break;
			}
		}
	}

	// 6. Distant HandChimes crystal pillar rings on phrase turns (bars 0, 4, 8, and close).
	if (Eighth == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 8 || bLastBar))
	{
		const int32 ChimePitch = StatementBar == 4 ? 26 : StatementBar == 8 ? 29 : 24;
		AddVoice(ETimbre::HandChimes, AcLandscapeDarkPitch(ChimePitch, bThreatened),
			0.026f * CrystalMakeup * Plan.Energy * Fade, 3.0f, 0.38f, true, ELayer::Ambient, 0.0f, 0.015f);
	}
}
