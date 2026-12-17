#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Delve's stealthy roguish prowl track, "Lantern Prowl": 4/4 at quarter = 90 in D Mixolydian
// (RootMidi = 50), four sixteen-bar statements (about 171 s) plus four rest bars (about 11 s).
// Tiptoeing SneakyBass, PizzicatoCello and off-beat ViolaPizzicato chucks with ClassicalGuitar
// comping, dry FrameDrumSmall, Wood clicks and TomMalletTuned accents under nimble BassRecorder
// and sly Clarinet melodies. Under active threat (bThreatened) D Mixolydian shifts to clean
// D-minor dark voicings (avoiding Eb-vs-A tritones), ambient drums drop to 40%, SneakyBass ducks
// to 55%, and heavy creatures omit SneakyBass and TomMalletTuned.

namespace
{
	struct FAcProwlChord
	{
		int32 BassLow;
		int32 BassHigh;
		int32 PizzCello[2];
		int32 ViolaPizz[2];
		int32 Guitar[3];
	};

	struct FAcProwlStatement
	{
		// Quiet prowl: bass, guitar, light frame drum and Clarinet entering only on Part B.
		bool bInterlude;
		// Swap Part A and Part B between BassRecorder and Clarinet.
		bool bSwap;
		// Fuller closing cadence with partner-instrument harmony on bars 14-15.
		bool bFull;
		float Energy;
	};
}

// Bright-curious D Mixolydian chords relative to D3 (MIDI 50): D, C, G, A(open).
static constexpr FAcProwlChord ProwlChords[] =
{
	{-12, -5, {0, 4}, {7, 12}, {0, 7, 16}},       // D
	{-14, -7, {-2, 2}, {5, 10}, {-2, 5, 14}},     // C
	{-7, 0, {-3, 0}, {5, 9}, {-3, 5, 12}},        // G
	{-5, 0, {-5, 2}, {7, 14}, {-5, 2, 14}}        // A(open)
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcProwlChord ProwlDarkChords[] =
{
	{-12, -5, {0, 3}, {7, 12}, {0, 7, 15}},       // Dm
	{-14, -7, {-2, 5}, {5, 10}, {-2, 5, 12}},     // C5/open
	{-7, 0, {-7, 0}, {5, 8}, {0, 5, 12}},         // Gm
	{-12, -5, {-5, 0}, {7, 12}, {-5, 0, 12}}      // Dm/A open (replaces A-Eb tritone)
};
enum : int32 { ProwlD, ProwlC, ProwlG, ProwlA };

static constexpr int32 ProwlHarmony[16] =
{
	ProwlD, ProwlC, ProwlG, ProwlD, ProwlG, ProwlD, ProwlC, ProwlA,
	ProwlG, ProwlA, ProwlD, ProwlG, ProwlC, ProwlG, ProwlA, ProwlD
};

// Nimble BassRecorder Part A melody (bars 0-7, steps 0..63), relative to D3 (50) (MIDI 59..69).
static constexpr FAcLandscapeNote ProwlPartA[] =
{
	{0, 12, 2}, {2, 16, 1}, {3, 17, 2}, {5, 19, 3},
	{8, 17, 2}, {10, 14, 2}, {12, 10, 4},
	{16, 9, 2}, {18, 12, 2}, {20, 17, 2}, {22, 16, 2},
	{24, 12, 6},
	{32, 17, 2}, {34, 16, 1}, {35, 14, 2}, {37, 12, 3},
	{40, 16, 2}, {42, 19, 2}, {44, 16, 4},
	{48, 14, 2}, {50, 17, 2}, {52, 14, 2}, {54, 10, 2},
	{56, 14, 3}, {59, 12, 3}
};

// Sly Clarinet Part B melody (bars 8-15, steps 64..127), relative to D3 (50) (MIDI 60..69,
// staying in Clarinet's warm woody middle register below the bright upper clarion takes).
static constexpr FAcLandscapeNote ProwlPartB[] =
{
	{64, 14, 3}, {67, 17, 2}, {69, 19, 3},
	{72, 17, 2}, {74, 16, 2}, {76, 14, 4},
	{80, 12, 2}, {82, 16, 2}, {84, 19, 2}, {86, 17, 2},
	{88, 17, 3}, {91, 12, 4},
	{96, 14, 2}, {98, 17, 2}, {100, 19, 2}, {102, 17, 2},
	{104, 17, 3}, {107, 14, 2}, {109, 12, 3},
	{112, 19, 2}, {114, 17, 2}, {116, 16, 2}, {118, 10, 2},
	{120, 12, 7}
};

// Closing partner-instrument lower harmony cadence on bars 14-15 in full statements (D4 -> A3).
static constexpr FAcLandscapeNote ProwlCloseHarmony[] =
{
	{112, 12, 4}, {116, 7, 4},
	{120, 7, 7}
};

// Four sixteen-bar statements (about 171 s) plus four rest bars (about 11 s).
static constexpr FAcProwlStatement ProwlPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, true, 0.98f},
	{true, false, false, 0.78f},
	{false, false, true, 0.94f}
};
static_assert(UE_ARRAY_COUNT(ProwlPlan) == AcDelveLanternProwlTrack.Statements);

static constexpr float ProwlUnitDb[8] = {0.0f, -2.5f, -1.4f, -2.6f, -0.7f, -2.5f, -1.5f, -2.6f};
static constexpr float ProwlPhraseDb[4] = {0.0f, -1.0f, -0.5f, -1.4f};
static constexpr float ProwlClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

static int32 ProwlPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat F# -> F, B -> Bb, and E lifts to F (avoiding Eb-vs-A tritones).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	const bool bLower = PitchClass == 4 || PitchClass == 9;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddDelveLanternProwl(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDelveLanternProwlTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcProwlStatement& Plan = ProwlPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 15;
	const float Fade = Position.bClosing && StatementBar >= 12 ? ProwlClosingFade[StatementBar - 12] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (ProwlUnitDb[Unit] + ProwlPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bThreatened ? 0.40f : 1.0f;
	constexpr float ProwlMakeup = 0.95f;

	const int32 ChordIdx = ProwlHarmony[StatementBar];
	const FAcProwlChord& Chord = bThreatened ? ProwlDarkChords[ChordIdx] : ProwlChords[ChordIdx];

	// Tiptoeing SneakyBass pocket (yields to heavy creatures; ducks to 55% in combat).
	if (!bHeavy)
	{
		const float BassScale = bThreatened ? 0.55f : 1.0f;
		if (Unit == 0)
		{
			const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.06f);
			AddVoice(ETimbre::SneakyBass, Chord.BassLow,
				0.044f * Level * BassScale * ProwlMakeup * Touch.Lift, 2.2f * EighthSeconds(),
				-0.14f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		else if ((!bLastBar || bThreatened) && (Unit == 3 || Unit == 4 || Unit == 6))
		{
			const int32 Tone = Unit == 4 ? Chord.BassLow : Chord.BassHigh;
			const float Weight = Unit == 4 ? 0.84f : Unit == 3 ? 0.72f : 0.68f;
			const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.06f);
			AddVoice(ETimbre::SneakyBass, Tone,
				0.044f * Weight * Level * BassScale * ProwlMakeup * Touch.Lift, 2.0f * EighthSeconds(),
				-0.14f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// PizzicatoCello stealth step and off-beat ViolaPizzicato chucks.
	if (!bLastBar || bThreatened)
	{
		if (Unit == 0 || Unit == 2 || Unit == 4 || Unit == 7)
		{
			const int32 Idx = (Unit == 0 || Unit == 4) ? 0 : 1;
			const float Weight = Unit == 0 ? 0.95f : Unit == 4 ? 0.84f : Unit == 2 ? 0.74f : 0.62f;
			const FHumanTouch Touch = GetHumanTouch(2, 0.008f, 0.08f);
			AddVoice(ETimbre::PizzicatoCello, Chord.PizzCello[Idx],
				0.042f * Weight * Level * ProwlMakeup * Touch.Lift, 2.0f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!Plan.bInterlude && (Unit == 2 || Unit == 6))
		{
			const float ChuckW = Unit == 2 ? 0.85f : 0.80f;
			for (int32 Voice = 0; Voice < 2; ++Voice)
			{
				const FHumanTouch Touch = GetHumanTouch(3 + Voice, 0.008f, 0.08f);
				AddVoice(ETimbre::ViolaPizzicato, Chord.ViolaPizz[Voice],
					0.026f * ChuckW * Level * ProwlMakeup * Touch.Lift, 1.4f * EighthSeconds(),
					0.24f, true, ELayer::Ambient, Touch.LateSeconds + Voice * 0.008f);
			}
		}
		// ClassicalGuitar crisp syncopated comping.
		if (Unit == 0 || Unit == 3 || Unit == 5)
		{
			const int32 Idx = Unit == 0 ? 0 : Unit == 3 ? 1 : 2;
			const float Weight = Unit == 0 ? 0.88f : Unit == 5 ? 0.82f : 0.78f;
			const FHumanTouch Touch = GetHumanTouch(5, 0.008f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[Idx],
				(bThreatened ? 0.044f : 0.038f) * Weight * Level * ProwlMakeup * Touch.Lift,
				2.8f * EighthSeconds(), 0.20f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else
	{
		if (Unit == 0)
		{
			AddVoice(ETimbre::PizzicatoCello, 0, 0.042f * Plan.Energy * Fade * ProwlMakeup,
				4.0f * EighthSeconds(), -0.22f, true, ELayer::Ambient);
		}
		if (Unit <= 2)
		{
			static constexpr int32 CloseGuitar[3] = {0, 7, 16};
			static constexpr float CloseW[3] = {0.90f, 0.82f, 0.74f};
			AddVoice(ETimbre::ClassicalGuitar, CloseGuitar[Unit],
				0.038f * CloseW[Unit] * Plan.Energy * Fade * ProwlMakeup, 5.5f * EighthSeconds(),
				0.20f, true, ELayer::Ambient);
		}
	}

	// Nimble BassRecorder and sly Clarinet trading Part A and Part B.
	const float LeadScale = bThreatened ? 0.90f : 1.0f;
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::Clarinet : ETimbre::BassRecorder;
		for (const FAcLandscapeNote& Note : ProwlPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.008f, 0.06f);
				AddVoice(LeadA, ProwlPitch(Note.Semitones, bThreatened),
					0.056f * Level * LeadScale * ProwlMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.18f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.035f);
				break;
			}
		}
	}

	for (const FAcLandscapeNote& Note : ProwlPartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.008f, 0.06f);
			if (Plan.bSwap && !Plan.bInterlude)
			{
				// BassRecorder takes Part B natively in its 0-1 st recorded range (C4..A4, MIDI 60..69).
				AddVoice(ETimbre::BassRecorder, ProwlPitch(Note.Semitones, bThreatened),
					0.054f * Level * LeadScale * ProwlMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.18f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.035f);
			}
			else
			{
				AddVoice(ETimbre::Clarinet, ProwlPitch(Note.Semitones, bThreatened),
					(Plan.bInterlude ? 0.048f : 0.056f) * Level * LeadScale * ProwlMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.040f);
			}
			break;
		}
	}

	if (Plan.bFull && !Plan.bInterlude)
	{
		const ETimbre CloseVoice = Plan.bSwap ? ETimbre::Clarinet : ETimbre::BassRecorder;
		for (const FAcLandscapeNote& Note : ProwlCloseHarmony)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
				AddVoice(CloseVoice, ProwlPitch(Note.Semitones, bThreatened),
					0.040f * Level * LeadScale * ProwlMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.20f, -0.18f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.040f);
				break;
			}
		}
	}

	// Dry tactile dungeon pocket: FrameDrumSmall, Wood clicks and TomMalletTuned.
	if (!bLastBar)
	{
		if (Unit == 0 || Unit == 3 || Unit == 4 || Unit == 6)
		{
			const float Weight = Unit == 0 ? 0.90f : Unit == 4 ? 0.74f : Unit == 6 ? 0.60f : 0.56f;
			const FHumanTouch Touch = GetHumanTouch(9, 0.008f, 0.08f);
			AddVoice(ETimbre::FrameDrumSmall, 0,
				0.026f * Weight * Level * DrumScale * ProwlMakeup * Touch.Lift, 0.45f,
				-0.06f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!Plan.bInterlude && (Unit == 2 || Unit == 6))
		{
			const FHumanTouch Touch = GetHumanTouch(10, 0.006f, 0.08f);
			AddVoice(ETimbre::Wood, 0,
				0.011f * (Unit == 2 ? 0.55f : 0.45f) * Level * DrumScale * ProwlMakeup * Touch.Lift, 0.16f,
				0.28f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!bHeavy && !Plan.bInterlude && StatementBar % 2 == 1 && Unit == 7)
		{
			const FHumanTouch Touch = GetHumanTouch(11, 0.008f, 0.08f);
			AddVoice(ETimbre::TomMalletTuned, -12,
				0.022f * Level * DrumScale * ProwlMakeup * Touch.Lift, 1.2f * EighthSeconds(),
				-0.18f, false, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0)
	{
		AddVoice(ETimbre::FrameDrumSmall, 0, 0.026f * Plan.Energy * Fade * DrumScale * ProwlMakeup,
			0.65f, -0.06f, false, ELayer::Ambient);
	}
}
