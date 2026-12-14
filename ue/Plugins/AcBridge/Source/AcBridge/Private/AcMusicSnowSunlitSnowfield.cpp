#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Snow's luminous morning snowfall track, "Sunlit Snowfield": 4/4 at quarter = 62 in D Lydian
// (RootMidi = 50), four ten-bar statements (about 155 s) plus three rest bars (about 12 s).
// Felt-soft OsirisPiano and OsirisPianoPedal, zero-stretch Flute and warm Ocarina trading floating
// Lydian airs over ConcertHarp, ViolaSection open fifths, whisper-soft distant HandChimes and
// OceanDrum breeze; no drums. Under threat D Lydian darkens into clean D-minor chord voicings
// and D-minor pentatonic melodies that keep the piano, harp and viola body full alongside
// combat drives and stingers; OsirisPianoPedal ducks to 55% in combat and yields to heavy
// creatures.

namespace
{
	struct FAcSunlitChord
	{
		int32 Pedal;
		int32 Piano[4];
		int32 Harp[4];
		int32 Violas[2];
	};

	struct FAcSunlitStatement
	{
		// Piano, harp, violas, chimes and ocean drum carry the snowfield quietly; flute and ocarina rest.
		bool bInterlude;
		// Flowing harp and piano eighth-note shimmer.
		bool bFlowing;
		// Flute takes a higher Lydian answer lift on the return (bars 8-9).
		bool bHighReturn;
		float Energy;
	};
}

// D Lydian chords relative to D3 (MIDI 50): D, E/D, F#m, E, A.
static constexpr FAcSunlitChord SunlitChords[] =
{
	{-12, {0, 7, 12, 16}, {0, 7, 16, 19}, {0, 7}},     // D
	{-12, {2, 6, 9, 14}, {2, 9, 14, 18}, {2, 9}},      // E/D
	{-8, {4, 7, 11, 16}, {4, 11, 16, 19}, {4, 11}},    // F#m
	{-10, {2, 6, 9, 14}, {2, 9, 14, 18}, {2, 9}},      // E
	{-5, {-5, 2, 7, 11}, {7, 11, 14, 19}, {2, 7}}      // A
};
// Clean D-minor/Phrygian combat voicings (zero A-Eb tritones or A-vs-Bb rubs against Flute/Ocarina or stingers).
static constexpr FAcSunlitChord SunlitDarkChords[] =
{
	{-12, {0, 7, 12, 15}, {0, 7, 15, 19}, {0, 7}},     // Dm
	{-12, {0, 5, 12, 15}, {0, 7, 12, 17}, {0, 7}},     // Dm/G open pedal (clean under Flute G5/A5 and D/A stinger)
	{-9, {3, 7, 10, 15}, {3, 10, 15, 19}, {0, 5}},     // F/Dm color (no clash with F5/G5/A5)
	{-7, {5, 8, 12, 17}, {5, 8, 12, 17}, {0, 5}},      // Gm
	{-12, {0, 7, 10, 15}, {0, 7, 12, 15}, {0, 7}}      // Dm7 over D pedal (replaces A-Eb diminished tritone)
};
enum : int32 { SunlitD, SunlitED, SunlitFsm, SunlitE, SunlitA };

static constexpr int32 SunlitHarmony[10] =
{
	SunlitD, SunlitED, SunlitFsm, SunlitD,
	SunlitE, SunlitFsm, SunlitA, SunlitD,
	SunlitED, SunlitD
};

// Zero-stretch Flute Lydian air (bars 0-3) and return (bars 8-9), relative to D3 (50).
static constexpr FAcLandscapeNote SunlitFluteNotes[] =
{
	{2, 24, 3}, {5, 28, 2}, {7, 30, 1},
	{8, 31, 4}, {12, 26, 3},
	{16, 28, 3}, {19, 31, 2}, {21, 30, 3},
	{24, 28, 2}, {26, 26, 2}, {28, 24, 4},
	{64, 30, 3}, {67, 31, 2}, {69, 28, 3},
	{72, 26, 2}, {74, 24, 6}
};

// Pure D-minor pentatonic (D F G A C) dark-mode flute air: zero Eb5/A tritones or stinger clashes.
static constexpr FAcLandscapeNote SunlitDarkFluteNotes[] =
{
	{2, 24, 3}, {5, 27, 2}, {7, 29, 1},
	{8, 31, 4}, {12, 27, 3},
	{16, 27, 3}, {19, 31, 2}, {21, 29, 3},
	{24, 29, 2}, {26, 27, 2}, {28, 24, 4},
	{64, 29, 3}, {67, 31, 2}, {69, 27, 3},
	{72, 22, 2}, {74, 24, 6}
};

// Higher Lydian flute return lift on bars 8-9 in statements 1 and 3.
static constexpr FAcLandscapeNote SunlitFluteHighReturn[] =
{
	{64, 31, 3}, {67, 30, 2}, {69, 31, 3},
	{72, 28, 2}, {74, 24, 6}
};

static constexpr FAcLandscapeNote SunlitDarkFluteHighReturn[] =
{
	{64, 31, 3}, {67, 29, 2}, {69, 31, 3},
	{72, 27, 2}, {74, 24, 6}
};

// Warm woody zero-stretch Ocarina Lydian answer (bars 4-7, steps 32..63), relative to D3 (50).
static constexpr FAcLandscapeNote SunlitOcarinaNotes[] =
{
	{32, 26, 3}, {35, 30, 2}, {37, 26, 3},
	{40, 28, 3}, {43, 23, 2}, {45, 28, 3},
	{48, 31, 3}, {51, 26, 2}, {53, 23, 3},
	{56, 26, 2}, {58, 28, 2}, {60, 24, 4}
};

// Pure D-minor pentatonic dark-mode ocarina answer (lands on D5 at bar 7 beat 1 with the stinger).
static constexpr FAcLandscapeNote SunlitDarkOcarinaNotes[] =
{
	{32, 27, 3}, {35, 29, 2}, {37, 27, 3},
	{40, 29, 3}, {43, 22, 2}, {45, 27, 3},
	{48, 31, 3}, {51, 27, 2}, {53, 22, 3},
	{56, 24, 2}, {58, 27, 2}, {60, 24, 4}
};

// Whisper-soft distant HandChimes snow glints.
static constexpr FAcLandscapeNote SunlitChimeNotes[] =
{
	{14, 30, 3}, {30, 36, 3}, {46, 31, 3}, {62, 36, 3}, {76, 36, 4}
};

// Four ten-bar statements (about 155 s) plus three rest bars (about 12 s).
static constexpr FAcSunlitStatement SunlitPlan[] =
{
	{false, false, false, 0.88f},
	{false, true, true, 0.96f},
	{true, true, false, 0.78f},
	{false, false, true, 0.90f}
};
static_assert(UE_ARRAY_COUNT(SunlitPlan) == AcSnowSunlitSnowfieldTrack.Statements);

static constexpr float SunlitUnitDb[8] = {0.0f, -2.8f, -1.6f, -2.8f, -0.8f, -2.8f, -1.8f, -3.0f};
static constexpr float SunlitPhraseDb[4] = {0.0f, -1.1f, -0.4f, -1.4f};
static constexpr float SunlitClosingFade[3] = {0.84f, 0.66f, 0.48f};

static int32 SunlitPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under threat D Lydian (D E F# G# A B C#) turns into D Phrygian (D Eb F G A Bb C).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	const bool bLower = PitchClass == 2 || PitchClass == 4 || PitchClass == 6 || PitchClass == 9 || PitchClass == 11;
	return Semitones - (bLower ? 1 : 0);
}

void FAcMusicRenderer::AddSnowSunlitSnowfield(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcSnowSunlitSnowfieldTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcSunlitStatement& Plan = SunlitPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 9;
	const float Fade = Position.bClosing && StatementBar >= 7 ? SunlitClosingFade[StatementBar - 7] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (SunlitUnitDb[Unit] + SunlitPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const float BarSeconds = 8.0f * EighthSeconds();
	const float Swell = Position.PieceBar == 0 ? 0.85f : 0.35f;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float SunlitMakeup = 0.96f;

	const int32 ChordIdx = SunlitHarmony[StatementBar];
	const FAcSunlitChord& Chord = bDarkMode ? SunlitDarkChords[ChordIdx] : SunlitChords[ChordIdx];

	// Felt OsirisPianoPedal roots (yield to heavy creatures, duck to 55% in combat) and ViolaSection body.
	if (Unit == 0)
	{
		if (!bHeavy)
		{
			const FHumanTouch Low = GetHumanTouch(1, 0.015f, 0.06f);
			const float PedalScale = bDarkMode ? 0.55f : 1.0f;
			AddVoice(ETimbre::OsirisPianoPedal, Chord.Pedal,
				0.036f * Plan.Energy * Fade * PedalScale * SunlitMakeup * Low.Lift, BarSeconds + 0.55f,
				-0.14f, true, ELayer::Ambient, Low.LateSeconds);
		}
		const float ViolaGain = bDarkMode ? 0.028f : 0.017f;
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(2 + Voice, 0.03f, 0.08f);
			AddVoice(ETimbre::ViolaSection, Chord.Violas[Voice],
				ViolaGain * Plan.Energy * Fade * SunlitMakeup * Viola.Lift, BarSeconds + 0.40f,
				Voice == 0 ? -0.26f : 0.26f, true, ELayer::Ambient, Viola.LateSeconds + Voice * 0.03f, Swell + 0.08f);
		}
		if (bDarkMode)
		{
			const FHumanTouch Inner = GetHumanTouch(4, 0.03f, 0.08f);
			const int32 InnerPitch = ChordIdx == SunlitE ? 5 : ChordIdx == SunlitED ? 12 : 3;
			AddVoice(ETimbre::ViolaSection, InnerPitch,
				0.022f * Plan.Energy * Fade * SunlitMakeup * Inner.Lift, BarSeconds + 0.40f,
				0.0f, true, ELayer::Ambient, Inner.LateSeconds + 0.04f, Swell + 0.10f);
		}
	}

	// Felt OsirisPiano and sparkling ConcertHarp interlocking arpeggios.
	if (!bLastBar || bDarkMode)
	{
		if (Unit % 2 == 0)
		{
			static constexpr float PianoWeights[4] = {1.00f, 0.78f, 0.84f, 0.74f};
			const int32 Idx = Unit / 2;
			const FHumanTouch Touch = GetHumanTouch(5, 0.012f, 0.08f);
			const float PianoGain = bDarkMode ? 0.062f : 0.050f;
			AddVoice(ETimbre::OsirisPiano, Chord.Piano[Idx],
				PianoGain * PianoWeights[Idx] * Level * SunlitMakeup * Touch.Lift, 4.5f * EighthSeconds(),
				-0.20f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		else
		{
			static constexpr float HarpWeights[4] = {0.72f, 0.82f, 0.76f, 0.64f};
			const int32 Idx = Unit / 2;
			if (Plan.bFlowing || bDarkMode || Idx != 3)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.012f, 0.08f);
				AddVoice(ETimbre::ConcertHarp, Chord.Harp[Idx],
					(bDarkMode ? 0.042f : 0.036f) * HarpWeights[Idx] * Level * SunlitMakeup * Touch.Lift,
					4.0f * EighthSeconds(), 0.24f, true, ELayer::Ambient, Touch.LateSeconds);
			}
		}
	}
	else
	{
		if (Unit == 0 || Unit == 1 || Unit == 2 || Unit == 4)
		{
			static constexpr int32 ClosePiano[4] = {0, 7, 12, 16};
			static constexpr float CloseWeights[4] = {0.95f, 0.80f, 0.85f, 0.75f};
			const int32 Idx = Unit == 4 ? 3 : Unit;
			AddVoice(ETimbre::OsirisPiano, SunlitPitch(ClosePiano[Idx], bDarkMode),
				0.044f * CloseWeights[Idx] * Plan.Energy * Fade * SunlitMakeup, 6.0f * EighthSeconds(),
				-0.20f, true, ELayer::Ambient);
		}
		if (Unit == 0 || Unit == 2 || Unit == 4)
		{
			static constexpr int32 CloseHarp[3] = {0, 16, 19};
			static constexpr float HarpCloseW[3] = {0.90f, 0.82f, 0.78f};
			AddVoice(ETimbre::ConcertHarp, SunlitPitch(CloseHarp[Unit / 2], bDarkMode),
				0.036f * HarpCloseW[Unit / 2] * Plan.Energy * Fade * SunlitMakeup, 6.0f * EighthSeconds(),
				0.24f, true, ELayer::Ambient);
		}
	}

	// Zero-stretch Flute and warm Ocarina trading floating Lydian airs (clean D minor pentatonic in combat).
	if (!Plan.bInterlude)
	{
		const float LeadScale = bDarkMode ? 0.80f : 1.0f;
		const bool bUseHighReturn = Plan.bHighReturn && StatementBar >= 8;
		const TConstArrayView<FAcLandscapeNote> FluteSeq = bDarkMode
			? (bUseHighReturn ? TConstArrayView<FAcLandscapeNote>(SunlitDarkFluteHighReturn)
				: TConstArrayView<FAcLandscapeNote>(SunlitDarkFluteNotes))
			: (bUseHighReturn ? TConstArrayView<FAcLandscapeNote>(SunlitFluteHighReturn)
				: TConstArrayView<FAcLandscapeNote>(SunlitFluteNotes));
		for (const FAcLandscapeNote& Note : FluteSeq)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.012f, 0.06f);
				AddVoice(ETimbre::Flute, Note.Semitones,
					0.044f * Level * LeadScale * SunlitMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.28f,
					-0.12f, true, ELayer::Ambient, Touch.LateSeconds, 0.055f);
				break;
			}
		}
		const TConstArrayView<FAcLandscapeNote> OcarinaSeq = bDarkMode
			? TConstArrayView<FAcLandscapeNote>(SunlitDarkOcarinaNotes)
			: TConstArrayView<FAcLandscapeNote>(SunlitOcarinaNotes);
		for (const FAcLandscapeNote& Note : OcarinaSeq)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.012f, 0.06f);
				AddVoice(ETimbre::Ocarina, Note.Semitones,
					0.040f * Level * LeadScale * SunlitMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.25f,
					0.16f, true, ELayer::Ambient, Touch.LateSeconds, 0.050f);
				break;
			}
		}
	}

	// Subtle distant HandChimes frost glints and OceanDrum snow breeze.
	for (const FAcLandscapeNote& Note : SunlitChimeNotes)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.08f);
			AddVoice(ETimbre::HandChimes, SunlitPitch(Note.Semitones, bDarkMode),
				0.014f * Level * SunlitMakeup * Touch.Lift, Note.Eighths * EighthSeconds() + 0.60f,
				0.34f, true, ELayer::Ambient, Touch.LateSeconds);
			break;
		}
	}
	if (Unit == 0 && (StatementBar == 0 || StatementBar == 4 || StatementBar == 8))
	{
		AddVoice(ETimbre::OceanDrum, 0, 0.012f * Plan.Energy * Fade * SunlitMakeup, 4.0f,
			StatementBar % 8 == 0 ? -0.34f : 0.34f, false, ELayer::Ambient);
	}
}
