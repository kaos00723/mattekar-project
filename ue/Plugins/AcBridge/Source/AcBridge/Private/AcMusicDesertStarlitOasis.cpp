#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Desert's slow nocturnal oasis track, "Starlit Oasis": 4/4 at quarter = 62 in D Hijaz
// (RootMidi = 50), four ten-bar statements (about 155 s) plus three rest bars (about 12 s).
// Sparse qanun-like ConcertHarp night arpeggios, woody ClarinetChalumeau answered an octave
// higher by silver FluteVibrato, zero-stretch Hang starlight harmonics, Contrabass and
// ViolaSection open-fifth horizon pedal, OceanDrum sand-breeze wash, and rare FingerCymbal.
// No beat drums; under threat F-sharp lowers to F (D Phrygian), heavy creatures duck the
// Contrabass bed to 55%, and nearby town activity adds a quiet oud/frame-drum murmur.

namespace
{
	struct FAcOasisChord
	{
		int32 Bass;
		int32 Violas[2];
		int32 Harp[4];
		// Two chord tones inside the Oud's recorded low range ({43..50} = {-7..0}) for town proximity.
		int32 TownOud[2];
	};

	struct FAcOasisStatement
	{
		// ConcertHarp, Hang and low strings carry the night alone; clarinet and flute rest.
		bool bInterlude;
		// Flowing harp figure with fuller eighth-note shimmer.
		bool bFlowing;
		// Silver FluteVibrato takes the higher answer phrase in bars 4-7.
		bool bHighAnswer;
		float Energy;
	};
}

// D Hijaz night chords relative to D3 (MIDI 50): D(open), Eb/D, Gm, Cm.
// The fifth (A) never sounds against Bb.
static constexpr FAcOasisChord OasisChords[] =
{
	{-12, {0, 7}, {0, 7, 12, 16}, {0, -5}},    // D(open): bass D2, violas D3/A3, harp D3-A3-D4-F#4, oud D3/A2
	{-12, {1, 8}, {1, 8, 12, 17}, {-7, -4}},   // Eb/D: bass D2, violas Eb3/Bb3, harp Eb3-Bb3-D4-G4, oud G2/Bb2
	{-7, {5, 8}, {5, 8, 12, 17}, {-7, -4}},    // Gm: bass G2, violas G3/Bb3, harp G3-Bb3-D4-G4, oud G2/Bb2
	{-14, {-2, 5}, {-2, 5, 10, 13}, {-2, -7}}, // Cm: bass C2, violas C3/G3, harp C3-G3-C4-Eb4, oud C3/G2
	{-12, {1, 8}, {1, 8, 13, 17}, {-7, -4}}    // EbHigh/D: bass D2, violas Eb3/Bb3, harp Eb3-Bb3-Eb4-G4, oud G2/Bb2
};
enum : int32 { OasisD, OasisEb, OasisGm, OasisCm, OasisEbHigh };

static constexpr int32 OasisHarmony[10] =
{
	OasisD, OasisEb, OasisGm, OasisD,
	OasisCm, OasisGm, OasisEbHigh, OasisD,
	OasisEbHigh, OasisD
};

// Woody ClarinetChalumeau opening melody (bars 0-3) and closing sigh (bars 8-9), relative to D3 (50).
static constexpr FAcLandscapeNote OasisChalumeauNotes[] =
{
	{2, 12, 3}, {5, 13, 2}, {7, 12, 1},
	{8, 8, 4}, {12, 7, 3},
	{16, 5, 3}, {19, 8, 2}, {21, 12, 3},
	{24, 16, 3}, {27, 13, 2}, {29, 12, 4},
	{64, 13, 3}, {67, 12, 2}, {69, 8, 3},
	{72, 7, 3}, {75, 0, 5}
};

// Silver FluteVibrato moonlit answer (bars 4-7, steps 32..63), relative to D3 (50).
static constexpr FAcLandscapeNote OasisFluteNotes[] =
{
	{34, 22, 3}, {37, 25, 2}, {39, 24, 1},
	{40, 20, 3}, {43, 24, 2}, {45, 29, 3},
	{48, 28, 3}, {51, 25, 2}, {53, 24, 3},
	{56, 20, 2}, {58, 19, 2}, {60, 24, 4}
};

// Higher FluteVibrato answer lift in statements 1 and 3 (bars 4-7): rises to A5 before settling.
static constexpr FAcLandscapeNote OasisFluteHighNotes[] =
{
	{34, 24, 3}, {37, 25, 2}, {39, 28, 1},
	{40, 29, 3}, {43, 31, 2}, {45, 29, 3},
	{48, 28, 3}, {51, 25, 2}, {53, 24, 3},
	{56, 22, 2}, {58, 20, 2}, {60, 24, 4}
};

// Shimmering zero-stretch Hang harmonics (native roots A4=19, Bb4=20, C5=22, D5=24).
static constexpr FAcLandscapeNote OasisHangNotes[] =
{
	{13, 19, 3}, {22, 20, 2}, {30, 24, 2},
	{38, 22, 2}, {46, 20, 2}, {54, 19, 2},
	{61, 24, 3}, {70, 20, 2}, {76, 24, 4}
};

// Four ten-bar statements (about 155 s) plus three rest bars (about 12 s).
static constexpr FAcOasisStatement OasisPlan[] =
{
	{false, false, false, 0.88f},
	{false, true, true, 0.96f},
	{true, true, false, 0.78f},
	{false, false, true, 0.90f}
};
static_assert(UE_ARRAY_COUNT(OasisPlan) == AcDesertStarlitOasisTrack.Statements);

static constexpr float OasisUnitDb[8] = {0.0f, -2.8f, -1.6f, -2.8f, -0.8f, -2.8f, -1.8f, -3.0f};
static constexpr float OasisPhraseDb[4] = {0.0f, -1.2f, -0.4f, -1.5f};
static constexpr float OasisClosingFade[3] = {0.84f, 0.66f, 0.48f};

static int32 OasisPitch(int32 Semitones, bool bDark)
{
	// Under threat F-sharp lowers to F (D Phrygian); Eb stays.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	return Semitones - (bDark && PitchClass == 4 ? 1 : 0);
}

void FAcMusicRenderer::AddDesertStarlitOasis(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDesertStarlitOasisTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcOasisStatement& Plan = OasisPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 9;
	const float Fade = Position.bClosing && StatementBar >= 7 ? OasisClosingFade[StatementBar - 7] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (OasisUnitDb[Unit] + OasisPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 8.0f * EighthSeconds();
	const float Swell = Position.PieceBar == 0 ? 0.85f : 0.32f;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float OasisMakeup = 1.04f;

	const FAcOasisChord& Chord = OasisChords[OasisHarmony[StatementBar]];

	// Sustained Contrabass horizon pedal and ViolaSection open fifths.
	if (Unit == 0)
	{
		if (StatementBar == 0 || StatementBar == 2 || StatementBar == 4 || StatementBar == 5 || StatementBar == 6 || StatementBar == 8)
		{
			const int32 HoldBars = (StatementBar == 0 || StatementBar == 6 || StatementBar == 8) ? 2 : 1;
			const FHumanTouch Low = GetHumanTouch(1, 0.025f, 0.06f);
			const float BassScale = bHeavy ? 0.55f : 1.0f;
			AddVoice(ETimbre::Contrabass, OasisPitch(Chord.Bass, bDarkMode),
				0.028f * Plan.Energy * Fade * BassScale * OasisMakeup * Low.Lift,
				HoldBars * BarSeconds + 0.35f, -0.14f, true, ELayer::Ambient, Low.LateSeconds, Swell);
		}
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(2 + Voice, 0.03f, 0.08f);
			AddVoice(ETimbre::ViolaSection, OasisPitch(Chord.Violas[Voice], bDarkMode),
				0.017f * Plan.Energy * Fade * OasisMakeup * Viola.Lift, BarSeconds + 0.35f,
				Voice == 0 ? -0.24f : 0.24f, true, ELayer::Ambient, Viola.LateSeconds + Voice * 0.03f, Swell + 0.08f);
		}
	}

	// Sparse qanun-like ConcertHarp night arpeggios.
	if (!bLastBar)
	{
		int32 ToneIndex = -1;
		float Weight = 0.0f;
		if (Unit == 0) { ToneIndex = 0; Weight = 1.00f; }
		else if (Unit == 2) { ToneIndex = 1; Weight = 0.78f; }
		else if (Unit == 3) { ToneIndex = 2; Weight = 0.85f; }
		else if (Unit == 5) { ToneIndex = 3; Weight = 0.75f; }
		else if (Unit == 6) { ToneIndex = 2; Weight = 0.65f; }
		else if (Plan.bFlowing && Unit == 7) { ToneIndex = 1; Weight = 0.54f; }
		if (ToneIndex >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(5, 0.012f, 0.08f);
			AddVoice(ETimbre::ConcertHarp, OasisPitch(Chord.Harp[ToneIndex], bDarkMode),
				0.044f * Weight * Level * OasisMakeup * Touch.Lift, 4.2f * EighthSeconds(),
				0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 || Unit == 1 || Unit == 2 || Unit == 4)
	{
		static constexpr int32 ClosingTones[4] = {0, 7, 12, 19};
		static constexpr float ClosingWeights[4] = {0.90f, 0.75f, 0.82f, 0.70f};
		const int32 Index = Unit == 4 ? 3 : Unit;
		const FHumanTouch Touch = GetHumanTouch(6, 0.012f, 0.08f);
		AddVoice(ETimbre::ConcertHarp, OasisPitch(ClosingTones[Index], bDarkMode),
			0.044f * ClosingWeights[Index] * Plan.Energy * Fade * OasisMakeup * Touch.Lift,
			6.0f * EighthSeconds(), 0.20f, true, ELayer::Ambient, Touch.LateSeconds);
	}

	// Woody ClarinetChalumeau and silver FluteVibrato trading phrases (resting in the interlude).
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : OasisChalumeauNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.012f, 0.06f);
				AddVoice(ETimbre::ClarinetChalumeau, OasisPitch(Note.Semitones, bDarkMode),
					0.060f * Level * OasisMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.25f,
					-0.16f, true, ELayer::Ambient, Touch.LateSeconds, 0.055f);
				break;
			}
		}
		const TConstArrayView<FAcLandscapeNote> FluteNotes = Plan.bHighAnswer
			? TConstArrayView<FAcLandscapeNote>(OasisFluteHighNotes)
			: TConstArrayView<FAcLandscapeNote>(OasisFluteNotes);
		for (const FAcLandscapeNote& Note : FluteNotes)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.012f, 0.06f);
				AddVoice(ETimbre::FluteVibrato, OasisPitch(Note.Semitones, bDarkMode),
					0.050f * Level * OasisMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.28f,
					0.18f, true, ELayer::Ambient, Touch.LateSeconds, 0.065f);
				break;
			}
		}
	}

	// Zero-stretch Hang starlight harmonics.
	for (const FAcLandscapeNote& Note : OasisHangNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(9, 0.010f, 0.08f);
			AddVoice(ETimbre::Hang, Note.Semitones, 0.022f * Level * OasisMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.55f, -0.34f, true, ELayer::Ambient, Touch.LateSeconds);
			break;
		}
	}

	// OceanDrum desert breeze wash and distant FingerCymbal chimes.
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 8))
	{
		AddVoice(ETimbre::OceanDrum, 0, 0.014f * Plan.Energy * Fade * OasisMakeup, 3.8f,
			StatementBar % 8 == 0 ? -0.30f : 0.30f, false, ELayer::Ambient);
	}
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 9))
	{
		AddVoice(ETimbre::FingerCymbal, 0, (StatementBar == 9 ? 0.008f : 0.010f) * Plan.Energy * Fade * OasisMakeup,
			3.0f, 0.38f, false, ELayer::Ambient);
	}

	// Meter-native Desert town proximity layer (quiet oud + frame drum murmur near a city).
	const float Activity = GetTownTrackActivity();
	if (Activity >= 0.001f && !bLastBar && (!Position.bClosing || StatementBar < 8))
	{
		if (Unit == 0 || Unit == 4)
		{
			const int32 OudTone = Chord.TownOud[Unit == 0 ? 0 : 1];
			AddVoice(ETimbre::Oud, OudTone, 0.024f * Activity * Plan.Energy * OasisMakeup,
				2.5f * EighthSeconds(), 0.28f, true, ELayer::Ambient);
		}
		if (Unit == 0 || Unit == 5)
		{
			AddVoice(ETimbre::FrameDrumSmall, 0, (Unit == 0 ? 0.014f : 0.009f) * Activity * Plan.Energy * OasisMakeup,
				0.40f, -0.22f, false, ELayer::Ambient);
		}
	}
}
