#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Marsh's laid-back boardwalk folk track, "Reed & Lantern": 4/4 at quarter = 84 in D Dorian
// (RootMidi = 50), four sixteen-bar statements (about 183 s) plus four rest bars (about 11 s).
// Warm fingerpicked ClassicalGuitar, FolkHarpLow, sparse tucked KalimbaKenya and Marimba drops
// over ContrabassPizzicato, soft LogDrum and muted FrameDrumSmall (no high-frequency shakers or
// scrapers), with soulful woody Reed (bassoon) and warm BassRecorder trading melodies. Under
// threat (bDarkMode) harmony shifts to clean D-minor/open-fifth dark voicings, ambient drums
// drop to 40%, low strings duck to 55%, and heavy creatures omit ContrabassPizzicato, FolkHarpLow
// and LogDrum.

namespace
{
	struct FAcReedChord
	{
		int32 Bass;
		int32 FolkHarp;
		int32 Guitar[4];
		int32 Kalimba[2];
		int32 Marimba[2];
	};

	struct FAcReedStatement
	{
		// Guitar, marimba, folk harp and light drums carry Part A quietly; BassRecorder enters Part B.
		bool bInterlude;
		// Swap Part A and Part B between Reed (bassoon) and BassRecorder (octave-adjusted).
		bool bSwap;
		// Fuller closing partner harmony on bars 14-15.
		bool bFull;
		float Energy;
	};
}

// Warm D Dorian chords relative to D3 (MIDI 50): Dm, C, G, F, Am.
static constexpr FAcReedChord ReedChords[] =
{
	{-12, -12, {0, 7, 12, 15}, {12, 19}, {7, 12}},     // Dm
	{-14, -10, {-2, 5, 10, 14}, {10, 17}, {5, 10}},    // C (FolkHarpLow 40 = -10)
	{-7, -7, {-3, 5, 9, 12}, {9, 17}, {5, 9}},         // G
	{-9, -9, {-5, 3, 7, 10}, {10, 19}, {3, 10}},       // F
	{-5, -5, {-5, 2, 7, 10}, {10, 19}, {7, 14}}        // Am
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcReedChord ReedDarkChords[] =
{
	{-12, -12, {0, 7, 12, 15}, {12, 19}, {7, 12}},     // Dm
	{-14, -10, {-2, 5, 10, 12}, {10, 17}, {5, 10}},    // C5/open
	{-7, -7, {0, 5, 12, 15}, {12, 17}, {5, 8}},        // Gm/D
	{-9, -9, {-5, 3, 7, 10}, {10, 19}, {3, 10}},       // F
	{-12, -12, {0, 7, 10, 15}, {10, 19}, {7, 12}}      // Dm7 (replaces Am/Eb tritone)
};
enum : int32 { ReedDm, ReedC, ReedG, ReedF, ReedAm };

static constexpr int32 ReedHarmony[16] =
{
	ReedDm, ReedC, ReedG, ReedDm, ReedF, ReedC, ReedAm, ReedDm,
	ReedG, ReedDm, ReedC, ReedG, ReedF, ReedG, ReedAm, ReedDm
};

// Soulful woody Reed (bassoon) Part A melody (bars 0-7, steps 0..63), relative to D3 (50) (MIDI 48..59).
// Stays within -2..+9 so BassRecorder (+12 -> MIDI 60..71, capped at 69) stays inside its 0-1 st range.
static constexpr FAcLandscapeNote ReedPartA[] =
{
	{0, 0, 3}, {3, 3, 2}, {5, 7, 3},
	{8, 5, 4}, {12, 2, 4},
	{16, 5, 3}, {19, 9, 2}, {21, 7, 3},
	{24, 0, 6},
	{32, 5, 3}, {35, 7, 2}, {37, 3, 3},
	{40, 5, 3}, {43, 2, 2}, {45, -2, 3},
	{48, 2, 3}, {51, 7, 2}, {53, 5, 3},
	{56, 0, 6}
};

// Warm woody BassRecorder Part B answer (bars 8-15, steps 64..127), relative to D3 (50) (MIDI 59..69).
static constexpr FAcLandscapeNote ReedPartB[] =
{
	{64, 17, 3}, {67, 19, 2}, {69, 17, 3},
	{72, 15, 3}, {75, 12, 5},
	{80, 14, 3}, {83, 17, 2}, {85, 14, 3},
	{88, 12, 3}, {91, 9, 5},
	{96, 15, 3}, {99, 19, 2}, {101, 17, 3},
	{104, 17, 3}, {107, 14, 2}, {109, 12, 3},
	{112, 14, 3}, {115, 10, 2}, {117, 14, 3},
	{120, 12, 7}
};

// Partner closing harmony on bars 14-15 in full statements (low D3->A2 for Reed; +12 for BassRecorder).
static constexpr FAcLandscapeNote ReedCloseLow[] =
{
	{112, 7, 4}, {116, 3, 4},
	{120, 0, 7}
};

// Four sixteen-bar statements (about 183 s) plus four rest bars (about 11 s).
static constexpr FAcReedStatement ReedPlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.96f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f}
};
static_assert(UE_ARRAY_COUNT(ReedPlan) == AcMarshReedAndLanternTrack.Statements);

static constexpr float ReedUnitDb[8] = {0.0f, -2.6f, -1.4f, -2.7f, -0.8f, -2.6f, -1.5f, -2.8f};
static constexpr float ReedPhraseDb[4] = {0.0f, -1.0f, -0.5f, -1.4f};
static constexpr float ReedClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.46f};

static int32 ReedPitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under threat lower B -> Bb and lift E -> F (avoiding Eb-vs-A tritones).
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	return Semitones - (PitchClass == 9 ? 1 : 0);
}

void FAcMusicRenderer::AddMarshReedAndLantern(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcMarshReedAndLanternTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcReedStatement& Plan = ReedPlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 8 + Unit;
	const bool bLastBar = StatementBar == 15;
	const float Fade = Position.bClosing && StatementBar >= 12 ? ReedClosingFade[StatementBar - 12] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (ReedUnitDb[Unit] + ReedPhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	const float DrumScale = bDarkMode ? 0.40f : 1.0f;
	constexpr float ReedMakeup = 0.97f;

	const int32 ChordIdx = ReedHarmony[StatementBar];
	const FAcReedChord& Chord = bDarkMode ? ReedDarkChords[ChordIdx] : ReedChords[ChordIdx];

	// ContrabassPizzicato and FolkHarpLow anchor (yield to heavy creatures; duck to 55% in combat).
	if (!bHeavy)
	{
		const float BassScale = bDarkMode ? 0.55f : 1.0f;
		if (Unit == 0 || ((!bLastBar || bDarkMode) && Unit == 4))
		{
			const FHumanTouch Touch = GetHumanTouch(1, 0.008f, 0.06f);
			AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
				0.038f * (Unit == 0 ? 1.0f : 0.72f) * Level * BassScale * ReedMakeup * Touch.Lift,
				3.2f * EighthSeconds(), -0.14f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (Unit == 0)
		{
			const FHumanTouch Touch = GetHumanTouch(2, 0.008f, 0.06f);
			AddVoice(ETimbre::FolkHarpLow, Chord.FolkHarp,
				0.042f * Level * BassScale * ReedMakeup * Touch.Lift, 4.5f * EighthSeconds(),
				-0.22f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}

	// Warm ClassicalGuitar boardwalk motion, warm Marimba drops, and subtle tucked KalimbaKenya.
	if (!bLastBar || bDarkMode)
	{
		if (Unit % 2 == 0)
		{
			static constexpr float GuitarW[4] = {0.95f, 0.76f, 0.84f, 0.72f};
			const int32 Idx = Unit / 2;
			const FHumanTouch Touch = GetHumanTouch(3, 0.008f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[Idx],
				(bDarkMode ? 0.048f : 0.044f) * GuitarW[Idx] * Level * ReedMakeup * Touch.Lift,
				3.2f * EighthSeconds(), -0.18f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (Unit == 1 || Unit == 5)
		{
			const int32 MarIdx = Unit == 1 ? 0 : 1;
			const FHumanTouch Touch = GetHumanTouch(4, 0.008f, 0.08f);
			AddVoice(ETimbre::Marimba, Chord.Marimba[MarIdx],
				0.026f * (Unit == 1 ? 0.72f : 0.76f) * Level * ReedMakeup * Touch.Lift,
				2.5f * EighthSeconds(), 0.20f, true, ELayer::Ambient, Touch.LateSeconds);
		}
		if (!Plan.bInterlude && (Unit == 3 || Unit == 6))
		{
			const int32 KalIdx = Unit == 3 ? 0 : 1;
			const FHumanTouch Touch = GetHumanTouch(5, 0.008f, 0.08f);
			AddVoice(ETimbre::KalimbaKenya, Chord.Kalimba[KalIdx],
				0.017f * (Unit == 3 ? 0.78f : 0.68f) * Level * ReedMakeup * Touch.Lift,
				2.8f * EighthSeconds(), 0.26f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit <= 3)
	{
		static constexpr int32 CloseGuitar[4] = {0, 7, 12, 15};
		static constexpr float CloseW[4] = {0.90f, 0.82f, 0.74f, 0.66f};
		AddVoice(ETimbre::ClassicalGuitar, CloseGuitar[Unit],
			0.044f * CloseW[Unit] * Plan.Energy * Fade * ReedMakeup, 5.5f * EighthSeconds(),
			-0.18f, true, ELayer::Ambient);
	}

	// Woody Reed (bassoon) and warm BassRecorder trading Part A and Part B.
	const float LeadScale = bDarkMode ? 0.88f : 1.0f;
	if (!Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : ReedPartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.06f);
				if (Plan.bSwap)
				{
					// BassRecorder takes Part A one octave up (C3..B3 -> C4..A4, +12, clamping B4 to A4 = 19).
					const int32 Raised = ReedPitch(Note.Semitones + 12, bDarkMode);
					AddVoice(ETimbre::BassRecorder, Raised > 19 ? 19 : Raised,
						0.052f * Level * LeadScale * ReedMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.24f, -0.14f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.048f);
				}
				else
				{
					AddVoice(ETimbre::Reed, ReedPitch(Note.Semitones, bDarkMode),
						0.054f * Level * LeadScale * ReedMakeup * Touch.Lift,
						Note.Eighths * EighthSeconds() + 0.26f, -0.14f, true, ELayer::Ambient,
						Touch.LateSeconds, 0.055f);
				}
				break;
			}
		}
	}

	for (const FAcLandscapeNote& Note : ReedPartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.06f);
			if (Plan.bSwap && !Plan.bInterlude)
			{
				// Reed (bassoon) takes Part B one octave down (B3..A4 -> B2..A3, -12, MIDI 47..57).
				AddVoice(ETimbre::Reed, ReedPitch(Note.Semitones - 12, bDarkMode),
					0.054f * Level * LeadScale * ReedMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.26f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.055f);
			}
			else
			{
				AddVoice(ETimbre::BassRecorder, ReedPitch(Note.Semitones, bDarkMode),
					(Plan.bInterlude ? 0.046f : 0.054f) * Level * LeadScale * ReedMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.24f, 0.14f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.048f);
			}
			break;
		}
	}

	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : ReedCloseLow)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
				// Partner instrument on distinct harmony pitches (never doubles lead in unison).
				const ETimbre Partner = Plan.bSwap ? ETimbre::BassRecorder : ETimbre::Reed;
				const int32 HarmPitch = Plan.bSwap ? ReedPitch(Note.Semitones + 12, bDarkMode)
					: ReedPitch(Note.Semitones, bDarkMode);
				AddVoice(Partner, HarmPitch,
					0.038f * Level * LeadScale * ReedMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.24f, -0.20f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.050f);
				break;
			}
		}
	}

	// Warm low-only swamp percussion: soft LogDrum and muted FrameDrumSmall (no high-frequency shakers).
	if (!bLastBar)
	{
		if (!bHeavy && (Unit == 0 || Unit == 4))
		{
			const FHumanTouch Touch = GetHumanTouch(9, 0.008f, 0.08f);
			AddVoice(ETimbre::LogDrum, 0,
				0.022f * (Unit == 0 ? 0.82f : 0.64f) * Level * DrumScale * ReedMakeup * Touch.Lift,
				0.60f, -0.16f, false, ELayer::Ambient, Touch.LateSeconds);
		}
		if (Unit == 2 || Unit == 6)
		{
			const FHumanTouch Touch = GetHumanTouch(10, 0.008f, 0.08f);
			AddVoice(ETimbre::FrameDrumSmall, 0,
				0.020f * (Unit == 2 ? 0.62f : 0.66f) * Level * DrumScale * ReedMakeup * Touch.Lift,
				0.45f, 0.10f, false, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else if (Unit == 0 && !bHeavy)
	{
		AddVoice(ETimbre::LogDrum, 0, 0.022f * 0.85f * Plan.Energy * Fade * DrumScale * ReedMakeup,
			0.65f, -0.16f, false, ELayer::Ambient);
	}
}
