#include "AcMusicRenderer.h"
#include "AcMusicLandscapePiece.h"

#include "Containers/ArrayView.h"
#include "Math/UnrealMathUtility.h"

// Delve's chamber-dungeon archive track, "Vaulted Archive": 3/4 at quarter = 68 in D Dorian
// (RootMidi = 50), five fourteen-bar statements (about 185 s) plus four rest bars (about 11 s).
// Interlocking ClassicalGuitar and HarpsichordLute arpeggios over sparse ContrabassPizzicato
// steps and breathing ViolaSection phrase swells (leaving open air between phrases), with woody
// ClarinetChalumeau and warm BassRecorder trading hushed melodies; no drums. Under active threat
// (bThreatened) harmony switches to clean D-minor/open-fifth dark voicings keeping guitar, lute
// and viola body alive alongside combat drives; heavy creatures clear ContrabassPizzicato.

namespace
{
	struct FAcArchiveChord
	{
		int32 Bass;
		int32 Guitar[4];
		int32 Lute[4];
		int32 Violas[2];
	};

	struct FAcArchiveStatement
	{
		// Guitar, lute and sparse pizzicato bass carry Part A quietly; BassRecorder enters Part B.
		bool bInterlude;
		// Swap Part A and Part B between ClarinetChalumeau and BassRecorder.
		bool bSwap;
		// Fuller arpeggio shimmer and closing clarinet harmony echo.
		bool bFull;
		float Energy;
	};
}

// D Dorian chords relative to D3 (MIDI 50): Dm, C, G/B, F, Am, G.
static constexpr FAcArchiveChord ArchiveChords[] =
{
	{-12, {0, 7, 12, 15}, {12, 15, 19, 24}, {0, 7}},     // Dm
	{-14, {-2, 5, 10, 14}, {10, 14, 17, 22}, {-2, 5}},   // C
	{-7, {-3, 5, 9, 12}, {9, 12, 17, 21}, {5, 12}},      // G/B
	{-9, {-5, 3, 7, 10}, {10, 15, 19, 22}, {3, 10}},     // F
	{-5, {-5, 2, 7, 10}, {7, 10, 14, 19}, {0, 7}},       // Am
	{-7, {-7, 0, 5, 9}, {9, 12, 17, 21}, {5, 12}}        // G
};

// Clean D-minor/open-fifth combat voicings (zero A-Eb tritones or low Bb-vs-A rubs).
static constexpr FAcArchiveChord ArchiveDarkChords[] =
{
	{-12, {0, 7, 12, 15}, {12, 15, 19, 24}, {0, 7}},     // Dm
	{-14, {-2, 5, 10, 12}, {10, 12, 17, 22}, {0, 7}},    // C5/open
	{-7, {0, 5, 12, 15}, {12, 15, 17, 22}, {0, 5}},      // Gm/D
	{-9, {-5, 3, 7, 10}, {10, 15, 19, 22}, {3, 10}},     // F
	{-12, {0, 7, 10, 15}, {10, 12, 19, 24}, {0, 7}},     // Dm7 (replaces Am/Eb tritone)
	{-7, {-7, 0, 5, 8}, {8, 12, 17, 20}, {0, 5}}         // Gm
};
enum : int32 { ArchDm, ArchC, ArchGB, ArchF, ArchAm, ArchG };

static constexpr int32 ArchiveHarmony[14] =
{
	ArchDm, ArchC, ArchGB, ArchDm, ArchF, ArchC, ArchAm, ArchDm,
	ArchG, ArchDm, ArchC, ArchAm, ArchG, ArchDm
};

// Woody ClarinetChalumeau Part A melody (bars 0-7, steps 0..47), relative to D3 (50).
static constexpr FAcLandscapeNote ArchivePartA[] =
{
	{0, 12, 3}, {3, 15, 2}, {5, 14, 1},
	{6, 10, 4}, {10, 12, 2},
	{12, 9, 3}, {15, 12, 2}, {17, 14, 1},
	{18, 12, 5},
	{24, 15, 3}, {27, 19, 2}, {29, 17, 1},
	{30, 14, 3}, {33, 12, 2}, {35, 10, 1},
	{36, 14, 3}, {39, 10, 3},
	{42, 12, 5}
};

// Warm BassRecorder Part B answer (bars 8-13, steps 48..83), relative to D3 (50).
static constexpr FAcLandscapeNote ArchivePartB[] =
{
	{48, 17, 3}, {51, 19, 2}, {53, 17, 1},
	{54, 15, 3}, {57, 12, 3},
	{60, 14, 3}, {63, 17, 2}, {65, 14, 1},
	{66, 10, 3}, {69, 14, 3},
	{72, 17, 3}, {75, 14, 2}, {77, 12, 1},
	{78, 12, 6}
};

// Higher ClarinetChalumeau answer harmony on bars 12-13 in full statements.
static constexpr FAcLandscapeNote ArchiveCloseEcho[] =
{
	{72, 12, 3}, {75, 10, 2}, {77, 7, 1},
	{78, 7, 6}
};

// Five fourteen-bar statements (about 185 s) plus four rest bars (about 11 s).
static constexpr FAcArchiveStatement ArchivePlan[] =
{
	{false, false, false, 0.90f},
	{false, true, false, 0.95f},
	{true, false, false, 0.78f},
	{false, false, true, 1.00f},
	{false, true, false, 0.88f}
};
static_assert(UE_ARRAY_COUNT(ArchivePlan) == AcDelveVaultedArchiveTrack.Statements);

static constexpr float ArchiveUnitDb[6] = {0.0f, -2.6f, -1.3f, -2.8f, -1.6f, -2.9f};
static constexpr float ArchivePhraseDb[4] = {0.0f, -1.1f, -0.5f, -1.4f};
static constexpr float ArchiveClosingFade[4] = {0.86f, 0.72f, 0.58f, 0.45f};

static int32 ArchivePitch(int32 Semitones, bool bDark)
{
	if (!bDark)
	{
		return Semitones;
	}
	// Under active threat lower B -> Bb and lift E -> F so zero Eb-vs-A tritones clash with stingers.
	const int32 PitchClass = (Semitones % 12 + 12) % 12;
	if (PitchClass == 2)
	{
		return Semitones + 1;
	}
	return Semitones - (PitchClass == 9 ? 1 : 0);
}

void FAcMusicRenderer::AddDelveVaultedArchive(uint64 Bar, int32 Unit)
{
	const FAcLandscapePosition Position = GetAcLandscapeTrackPosition(Bar, AcDelveVaultedArchiveTrack);
	if (Position.bResting)
	{
		return;
	}
	const FAcArchiveStatement& Plan = ArchivePlan[Position.Statement];
	const int32 StatementBar = Position.StatementBar;
	const int32 Step = StatementBar * 6 + Unit;
	const bool bLastBar = StatementBar == 13;
	const float Fade = Position.bClosing && StatementBar >= 10 ? ArchiveClosingFade[StatementBar - 10] : 1.0f;
	const float Shape = FMath::Pow(10.0f, (ArchiveUnitDb[Unit] + ArchivePhraseDb[StatementBar % 4]) / 20.0f);
	const float Level = Plan.Energy * Fade * Shape;
	const bool bHeavy = IsAcMusicHeavyCreatureNear(ScoreParameters);
	constexpr float ArchiveMakeup = 0.85f;

	const int32 ChordIdx = ArchiveHarmony[StatementBar];
	const FAcArchiveChord& Chord = bThreatened ? ArchiveDarkChords[ChordIdx] : ArchiveChords[ChordIdx];

	// Sparse ContrabassPizzicato footsteps (yield to heavy creatures; duck to 60% in combat).
	if (!bHeavy && Unit == 0)
	{
		const FHumanTouch Low = GetHumanTouch(1, 0.010f, 0.06f);
		const float BassScale = bThreatened ? 0.60f : 1.0f;
		AddVoice(ETimbre::ContrabassPizzicato, Chord.Bass,
			0.036f * Plan.Energy * Fade * BassScale * ArchiveMakeup * Low.Lift, 3.8f * EighthSeconds(),
			-0.14f, true, ELayer::Ambient, Low.LateSeconds);
	}

	// Breathing ViolaSection phrase swells ONLY on phrase starts (bars 0, 4, 8, 12; continuous in combat).
	if (Unit == 0 && (bThreatened || StatementBar % 4 == 0))
	{
		const float ViolaGain = bThreatened ? 0.022f : 0.015f;
		const float ViolaDur = bThreatened ? (6.0f * EighthSeconds() + 0.35f) : (9.0f * EighthSeconds());
		for (int32 Voice = 0; Voice < 2; ++Voice)
		{
			const FHumanTouch Viola = GetHumanTouch(2 + Voice, 0.025f, 0.08f);
			AddVoice(ETimbre::ViolaSection, Chord.Violas[Voice],
				ViolaGain * Plan.Energy * Fade * ArchiveMakeup * Viola.Lift, ViolaDur,
				Voice == 0 ? -0.26f : 0.26f, true, ELayer::Ambient, Viola.LateSeconds + Voice * 0.03f,
				bThreatened ? 0.35f : 0.85f);
		}
	}

	// Interlocking ClassicalGuitar and HarpsichordLute 3/4 chamber arpeggios.
	if (!bLastBar || bThreatened)
	{
		int32 GuitarIdx = -1;
		float GuitarW = 0.0f;
		if (Unit == 0) { GuitarIdx = 0; GuitarW = 1.00f; }
		else if (Unit == 2) { GuitarIdx = 1; GuitarW = 0.78f; }
		else if (Unit == 4) { GuitarIdx = 2; GuitarW = 0.82f; }
		else if (Unit == 5) { GuitarIdx = 3; GuitarW = 0.62f; }
		if (GuitarIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(5, 0.010f, 0.08f);
			AddVoice(ETimbre::ClassicalGuitar, Chord.Guitar[GuitarIdx],
				(bThreatened ? 0.048f : 0.044f) * GuitarW * Level * ArchiveMakeup * Touch.Lift,
				4.0f * EighthSeconds(), -0.24f, true, ELayer::Ambient, Touch.LateSeconds);
		}

		int32 LuteIdx = -1;
		float LuteW = 0.0f;
		if (Unit == 1) { LuteIdx = 0; LuteW = 0.76f; }
		else if (Unit == 3) { LuteIdx = 1; LuteW = 0.84f; }
		else if (Unit == 4 && (Plan.bFull || bThreatened)) { LuteIdx = 2; LuteW = 0.72f; }
		else if (Unit == 5) { LuteIdx = 3; LuteW = 0.64f; }
		if (LuteIdx >= 0)
		{
			const FHumanTouch Touch = GetHumanTouch(6, 0.010f, 0.08f);
			AddVoice(ETimbre::HarpsichordLute, Chord.Lute[LuteIdx],
				0.028f * LuteW * Level * ArchiveMakeup * Touch.Lift,
				3.4f * EighthSeconds(), 0.26f, true, ELayer::Ambient, Touch.LateSeconds);
		}
	}
	else
	{
		if (Unit <= 3)
		{
			static constexpr int32 CloseGuitar[4] = {0, 7, 12, 15};
			static constexpr float CloseW[4] = {0.95f, 0.80f, 0.85f, 0.72f};
			AddVoice(ETimbre::ClassicalGuitar, CloseGuitar[Unit],
				0.044f * CloseW[Unit] * Plan.Energy * Fade * ArchiveMakeup, 5.5f * EighthSeconds(),
				-0.24f, true, ELayer::Ambient);
		}
		if (Unit == 0 || Unit == 2 || Unit == 4)
		{
			static constexpr int32 CloseLute[3] = {12, 19, 24};
			static constexpr float LuteCloseW[3] = {0.90f, 0.80f, 0.75f};
			AddVoice(ETimbre::HarpsichordLute, CloseLute[Unit / 2],
				0.028f * LuteCloseW[Unit / 2] * Plan.Energy * Fade * ArchiveMakeup, 5.0f * EighthSeconds(),
				0.26f, true, ELayer::Ambient);
		}
	}

	// ClarinetChalumeau and BassRecorder trading Part A and Part B (Part A rests in interlude).
	const float LeadScale = bThreatened ? 0.88f : 1.0f;
	if (!Plan.bInterlude)
	{
		const ETimbre LeadA = Plan.bSwap ? ETimbre::BassRecorder : ETimbre::ClarinetChalumeau;
		for (const FAcLandscapeNote& Note : ArchivePartA)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(7, 0.010f, 0.06f);
				AddVoice(LeadA, ArchivePitch(Note.Semitones, bThreatened),
					(Plan.bSwap ? 0.056f : 0.054f) * Level * LeadScale * ArchiveMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.26f, -0.12f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.055f);
				break;
			}
		}
	}

	const ETimbre LeadB = (Plan.bSwap && !Plan.bInterlude) ? ETimbre::ClarinetChalumeau : ETimbre::BassRecorder;
	for (const FAcLandscapeNote& Note : ArchivePartB)
	{
		if (Note.Step == Step)
		{
			const FHumanTouch Touch = GetHumanTouch(8, 0.010f, 0.06f);
			AddVoice(LeadB, ArchivePitch(Note.Semitones, bThreatened),
				(Plan.bInterlude ? 0.048f : 0.056f) * Level * LeadScale * ArchiveMakeup * Touch.Lift,
				Note.Eighths * EighthSeconds() + 0.24f, 0.14f, true, ELayer::Ambient,
				Touch.LateSeconds, 0.050f);
			break;
		}
	}

	if (Plan.bFull && !Plan.bInterlude)
	{
		for (const FAcLandscapeNote& Note : ArchiveCloseEcho)
		{
			if (Note.Step == Step)
			{
				const FHumanTouch Touch = GetHumanTouch(9, 0.012f, 0.06f);
				AddVoice(ETimbre::ClarinetChalumeau, ArchivePitch(Note.Semitones, bThreatened),
					0.036f * Level * LeadScale * ArchiveMakeup * Touch.Lift,
					Note.Eighths * EighthSeconds() + 0.24f, -0.22f, true, ELayer::Ambient,
					Touch.LateSeconds, 0.060f);
				break;
			}
		}
	}
}
