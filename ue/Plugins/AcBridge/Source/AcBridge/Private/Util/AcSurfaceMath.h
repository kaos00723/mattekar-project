#pragma once

// Pure presentation math for ADR 0016 weather surface response. Kept independent of UE
// types (like AcWeatherMath) so the compile-time checks below cover the values that
// UAcSurfaceResponseDomain resolves and publishes into MPC_AcWeather, and so the
// wetness/snow resolution is unit-tested without a live client. Only this scalar math is
// offline-reproducible; the GPU snow-accumulation render target is not (ADR 0016 section 6,
// "Determinism scope"). All state advance uses a fixed timestep so build-up/melt do not
// vary with frame rate.
namespace AcSurfaceMath
{
	constexpr float Clamp01(float V)
	{
		return V < 0.0f ? 0.0f : (V > 1.0f ? 1.0f : V);
	}

	// --- Wetness (ADR 0016 section 4) --------------------------------------------------
	// The wetness a surface trends toward: live rain intensity gated by sky exposure
	// (1 = fully open to the sky, 0 = fully sheltered). A sheltered surface never wets.
	constexpr float WetnessTarget(float RainIntensity, float Exposure)
	{
		return Clamp01(RainIntensity) * Clamp01(Exposure);
	}

	// A wall covered at its own pixel may still face open rain immediately outside the building
	// footprint. Probe ACCV along the outward normal; a real overhang remains covered at both samples.
	constexpr float ExteriorWallExposure(float SkyOpen, float OutwardSkyOpen,
		float AbsNormalZ, float WallResponse)
	{
		const float Vertical = 1.0f - Clamp01(AbsNormalZ);
		const float Wall = Clamp01(OutwardSkyOpen) * Vertical * Clamp01(WallResponse);
		const float Open = Clamp01(SkyOpen);
		return Open > Wall ? Open : Wall;
	}

	constexpr float LocalActorSurfaceResponse(bool bIndoors, float OutdoorResponse)
	{
		return bIndoors ? 0.0f : Clamp01(OutdoorResponse);
	}

	constexpr int LocalActorSnowMode(bool bIndoors, int OutdoorMode)
	{
		return bIndoors ? 0 : OutdoorMode;
	}

	// Default wet/dry rates (fraction per second): surfaces wet up quickly and dry down
	// slowly, the asymmetry that reads as "still damp after the rain stops".
	constexpr float WetPerSec = 0.125f;       // 8 s to fully wet
	constexpr float DryPerSec = 1.0f / 90.0f; // 90 s to fully dry

	// Frame-rate-independent asymmetric approach toward Target over Dt seconds, using the
	// fast rate when wetting up and the slow rate when drying down. A rate-limited step
	// (not exp) keeps this constexpr and exactly reproducible in the fixtures below.
	constexpr float ApproachAsym(float Current, float Target, float Dt, float WetRate, float DryRate)
	{
		const float Step = (Target > Current ? WetRate : DryRate) * (Dt > 0.0f ? Dt : 0.0f);
		const float Delta = Target - Current;
		if (Delta > Step) { return Current + Step; }
		if (Delta < -Step) { return Current - Step; }
		return Target;
	}

	// --- Snowfall rate (ADR 0016 section 6; consumed by the P4 weather seam extension) --
	// Renderer-synthesized "how hard it is snowing globally right now" from the selected
	// profile's precipitation intensity and cloud/storm state -- deliberately decoupled from
	// the client's player-local, rain-derived, 0.25-floored snow value, and reaching 0 on any
	// precipitation-free profile so melt actually runs. Cloud coverage and storm capability
	// only SHAPE an active snowfall; a dry cloudy sky must not snow, or the whole snow stack
	// (accumulation sim, Ultra shell, drivers) runs forever under ordinary overcast weather.
	// WHERE snow settles is a separate per-texel gate (snow-climate terrain type AND open
	// sky), not this global value.
	//
	// The driver also has to know WHETHER it is snowing at all: only snow-family precipitation
	// wakes it. Rain (or dust/ash) in any climate leaves it at 0, so a long warm-region
	// rainstorm can never integrate depth on a leaky gate-boundary texel (#1074). A future
	// "winter mode" that turns a temperate region snowy reclassifies its climate, so its
	// precipitation becomes snow and flows through this same gate rather than arriving as rain.
	constexpr float SnowfallRate(float PrecipIntensity, float CloudCoverage, bool bStorm,
		bool bPrecipitationIsSnow)
	{
		return bPrecipitationIsSnow && PrecipIntensity > 0.0f
			? Clamp01(PrecipIntensity * 0.85f + CloudCoverage * 0.10f + (bStorm ? 0.05f : 0.0f))
			: 0.0f;
	}

	// Per-texel settling affinity from the same two terrain layers + road coverage used by
	// M_AcTerrainSplat, then gated by baked sky exposure. The caller owns the terrain-type ->
	// snow-climate classification; this pure blend is shared with the offline fixtures.
	constexpr float SnowGate(bool bBaseSnow, bool bOverlaySnow, float OverlayWeight,
		float RoadWeight, float SkyExposure)
	{
		const float Base = bBaseSnow ? 1.0f : 0.0f;
		const float Overlay = bOverlaySnow ? 1.0f : 0.0f;
		const float Terrain = Base + (Overlay - Base) * Clamp01(OverlayWeight);
		return Terrain * (1.0f - Clamp01(RoadWeight)) * Clamp01(SkyExposure);
	}

	// Linear control-weight reconstruction shared by the CPU snow gate. The terrain material
	// samples its authored blend/road weight texture bilinearly; rebuilding the snow gate with a
	// nearest source texel makes an otherwise smooth cleared road edge visibly stair-step.
	constexpr float BilinearControlWeight(float V00, float V10, float V01, float V11,
		float Tx, float Ty)
	{
		const float X = Clamp01(Tx);
		const float Y = Clamp01(Ty);
		const float A = V00 + (V10 - V00) * X;
		const float B = V01 + (V11 - V01) * X;
		return A + (B - A) * Y;
	}

	constexpr float CenteredControlCoordinate(int DestIndex, int DestResolution,
		int SourceResolution)
	{
		return (static_cast<float>(DestIndex) + 0.5f) *
			static_cast<float>(SourceResolution) / static_cast<float>(DestResolution) - 0.5f;
	}

	// Generated terrain supplies this as vertex color R. Flat terrain retains only a trace
	// micro-pooling allowance, while vertices below their eight-neighbour mean receive
	// progressively more collection area. The material applies its independent low-slope
	// gate before the finer rain-dependent/noise mask.
	constexpr float PuddleCollection(float CenterHeightCm, float NeighborAverageHeightCm)
	{
		const float Depression = Clamp01((NeighborAverageHeightCm - CenterHeightCm) / 60.0f);
		return Clamp01(0.02f + Depression * 0.98f);
	}

	// --- Snow depth accumulation / melt (ADR 0016 section 6; P4) -----------------------
	// Advance snow depth (metres) on a fixed timestep: accumulate while the per-texel gate
	// holds (bSettles = snow climate AND open sky) at a rate scaled by the snowfall rate,
	// else melt. Clamped to MaxDepth. The GPU accumulation buffer integrates the same rule;
	// this pure form is what the fixtures cover.
	constexpr float AccumPerSec = 0.02f;  // m/s at full snowfall
	constexpr float MeltPerSec = 0.004f;  // m/s while not settling
	constexpr float MaxDepth = 0.30f;     // m
	// Dynamic actors (characters, NPCs, creatures) normalize snow cover against 0.22 m.
	// Capping dynamic depth at that full-cover depth avoids a flat plateau before a carried
	// dusting begins to fade indoors; indoor/sheltered melt clears a full storm dusting over
	// roughly 29 seconds (#8432).
	constexpr float DynamicSnowFullDepthM = 0.22f;
	constexpr float DynamicIndoorMeltPerSec = 0.0075f;
	// The SurfaceSnowHistory a static placement publishes: its weather-driven snow depth against the
	// same full-cover depth, never below the winter cover it rests under between snowfalls (#8931).
	constexpr float StaticSnowHistory(float DepthM, float RestingFloor)
	{
		const float Weather = Clamp01(DepthM / DynamicSnowFullDepthM);
		const float Floor = Clamp01(RestingFloor);
		return Weather > Floor ? Weather : Floor;
	}
	constexpr float DynamicShelterExposureThreshold = 0.5f;

	constexpr float SmoothStep01(float Edge0, float Edge1, float Value)
	{
		if (Edge1 <= Edge0)
		{
			return Value < Edge0 ? 0.0f : 1.0f;
		}
		const float T = Clamp01((Value - Edge0) / (Edge1 - Edge0));
		return T * T * (3.0f - 2.0f * T);
	}

	// AC cell ids: low 16 bits < 0x0100 are exterior landblock cells (0x0001..0x0040);
	// >= 0x0100 are interior EnvCells (surface buildings and dungeons).
	constexpr bool IsInteriorEnvCell(unsigned int CellId)
	{
		return CellId != 0u && (CellId & 0xFFFFu) >= 0x0100u;
	}

	// Matches surface_weather_graph.py build_sky_open: ACCV v3 stores two independent
	// roof SDF/height layers (R/G lower, B/A upper). Any layer covering above SurfaceM
	// shelters the point; standing above both roofs stays open to the sky.
	constexpr float CoverageSkyExposure(float LayerR, float LayerG, float LayerB, float LayerA,
		float RoofBaseM, float RoofRangeM, float SurfaceM, bool bHasHeight)
	{
		if (!bHasHeight)
		{
			return 1.0f;
		}
		const float LowerInside = SmoothStep01(0.35f, 0.65f, LayerR);
		const float UpperInside = SmoothStep01(0.35f, 0.65f, LayerB);
		const float LowerZ = RoofBaseM + LayerG * RoofRangeM;
		const float UpperZ = RoofBaseM + LayerA * RoofRangeM;
		const float LowerCovers = LowerInside * (LowerZ >= SurfaceM + 0.05f ? 1.0f : 0.0f);
		const float UpperCovers = UpperInside * (UpperZ >= SurfaceM + 0.05f ? 1.0f : 0.0f);
		const float MaxCover = LowerCovers > UpperCovers ? LowerCovers : UpperCovers;
		return 1.0f - Clamp01(MaxCover);
	}

	// Per-actor shelter decision (#8432): enclosed dungeons, interior EnvCells (surface
	// buildings), and roof-covered exterior spots (porches/awnings) shelter an actor from
	// snowfall independent of the viewer's own shelter.
	constexpr bool IsDynamicActorSheltered(bool bSuppressOverworld, unsigned int CellId,
		float SkyExposure)
	{
		return bSuppressOverworld || IsInteriorEnvCell(CellId) ||
			Clamp01(SkyExposure) < DynamicShelterExposureThreshold;
	}

	constexpr float DynamicActorSnowGate(bool bSuppressOverworld, unsigned int CellId,
		float SkyExposure, float SampledSettlementGate)
	{
		if (IsDynamicActorSheltered(bSuppressOverworld, CellId, SkyExposure))
		{
			return 0.0f;
		}
		const float Gate = Clamp01(SampledSettlementGate);
		const float Open = Clamp01(SkyExposure);
		return Gate < Open ? Gate : Open;
	}

	// When a dynamic actor is first observed, seed its snow depth from the local terrain only
	// when exposed to settling snow right there. An NPC standing indoors or under a roof starts
	// dry (0) and never inherits a coarse landblock depth.
	constexpr float InitialDynamicSnowDepth(bool bSuppressOverworld, unsigned int CellId,
		float SkyExposure, float SampledSettlementGate, float TerrainSnowDepthM)
	{
		const float Gate = DynamicActorSnowGate(
			bSuppressOverworld, CellId, SkyExposure, SampledSettlementGate);
		if (Gate <= 0.0f || TerrainSnowDepthM <= 0.0f)
		{
			return 0.0f;
		}
		const float Seed = TerrainSnowDepthM * Gate;
		return Seed > DynamicSnowFullDepthM ? DynamicSnowFullDepthM : Seed;
	}

	constexpr float AdvanceDynamicSnowDepth(float DepthM, float SettlementGate, bool bSheltered,
		bool bMoving, float TotalSeconds, float FallIntegral, float DrySeconds)
	{
		const float Gate = bSheltered ? 0.0f : Clamp01(SettlementGate);
		const float SafeTotal = TotalSeconds > 0.0f ? TotalSeconds : 0.0f;
		const float SafeFall = FallIntegral > 0.0f ? FallIntegral : 0.0f;
		const float SafeDry = DrySeconds > 0.0f ? DrySeconds : 0.0f;
		float Next = DepthM;
		if (Gate > 0.0f)
		{
			const float MotionRetention = bMoving ? 0.20f : 1.0f;
			Next += AccumPerSec * SafeFall * Gate * MotionRetention;
			Next -= MeltPerSec * SafeDry;
		}
		else
		{
			const float MeltRate = bSheltered ? DynamicIndoorMeltPerSec : MeltPerSec;
			Next -= MeltRate * SafeTotal;
		}
		if (Next < 0.0f)
		{
			return 0.0f;
		}
		return Next > DynamicSnowFullDepthM ? DynamicSnowFullDepthM : Next;
	}

	struct DynamicActorWeatherPresentation
	{
		float ResponseStrength;
		float SnowHistory;
		int SnowMode;
		bool bUseCoverageHeight;
	};

	// Resolve per-actor surface-weather parameters (#8432):
	// - Weather disabled (dungeon or surface detail off): dry and snow-free.
	// - Sheltered actor with no carried snow: dry and mode 0 (never reads global SnowCover).
	// - Sheltered actor carrying snow walked in from a storm: dry (ResponseStrength = 0 keeps
	//   wetness off indoors), mode 2 reading the fading SnowHistory, and per-pixel roof coverage
	//   suspended while the carried dusting melts so it fades over tens of seconds instead of
	//   snapping off at the doorway.
	// - Exposed outdoor actor: keeps its outdoor response and landblock coverage height.
	constexpr DynamicActorWeatherPresentation ResolveDynamicActorWeather(bool bWeatherEnabled,
		bool bActorSheltered, float NormalizedSnowHistory, int OutdoorSnowMode,
		float OutdoorResponse, bool bLandblockHasCoverageHeight)
	{
		if (!bWeatherEnabled)
		{
			return DynamicActorWeatherPresentation{0.0f, 0.0f, 0, bLandblockHasCoverageHeight};
		}
		const float History = Clamp01(NormalizedSnowHistory);
		if (bActorSheltered)
		{
			const bool bHasCarriedDusting = History > (1.0f / 255.0f);
			return DynamicActorWeatherPresentation{
				0.0f,
				bHasCarriedDusting ? History : 0.0f,
				bHasCarriedDusting ? 2 : 0,
				!bHasCarriedDusting && bLandblockHasCoverageHeight};
		}
		const int Mode = OutdoorSnowMode < 0 ? 0 : (OutdoorSnowMode > 2 ? 2 : OutdoorSnowMode);
		return DynamicActorWeatherPresentation{
			Clamp01(OutdoorResponse),
			History,
			Mode,
			bLandblockHasCoverageHeight};
	}

	constexpr float AdvanceSnowDepthWeighted(float Depth, float SnowfallRateValue,
		float SettlementGate, float Dt)
	{
		const float D = Dt > 0.0f ? Dt : 0.0f;
		const float Gate = Clamp01(SettlementGate);
		const float Next = Gate > 0.0f && SnowfallRateValue > 0.0f
			? Depth + AccumPerSec * Clamp01(SnowfallRateValue) * Gate * D
			: Depth - MeltPerSec * D;
		return Next < 0.0f ? 0.0f : (Next > MaxDepth ? MaxDepth : Next);
	}

	constexpr float AdvanceSnowDepth(float Depth, float SnowfallRateValue, bool bSettles, float Dt)
	{
		return AdvanceSnowDepthWeighted(Depth, SnowfallRateValue, bSettles ? 1.0f : 0.0f, Dt);
	}

	// Lazy history advance over integrated weather time. A positive authored gate accumulates
	// during snowfall and melts only during dry time; a closed gate melts throughout elapsed time.
	// This is the CPU twin of the active GPU update and lets inactive landblock/placement records
	// catch up without per-frame work.
	constexpr float AdvanceSnowDepthIntegrals(float Depth, float SettlementGate,
		float TotalSeconds, float FallIntegral, float DrySeconds)
	{
		const float Gate = Clamp01(SettlementGate);
		const float Next = Gate > 0.0f
			? Depth + AccumPerSec * (FallIntegral > 0.0f ? FallIntegral : 0.0f) * Gate -
				MeltPerSec * (DrySeconds > 0.0f ? DrySeconds : 0.0f)
			: Depth - MeltPerSec * (TotalSeconds > 0.0f ? TotalSeconds : 0.0f);
		return Next < 0.0f ? 0.0f : (Next > MaxDepth ? MaxDepth : Next);
	}

	// #7913 season fences. A season change moves the snow gate, but an inactive record catches up lazily, later,
	// through whatever gate is current then. Split its catch-up at every change since its cursor and settle each
	// span through the gate of the season that held during it: a storm before Winter came on cannot deposit
	// through the gate Winter opened, and the snow that fell while Winter held survives Winter going off.
	struct SnowIntegrals
	{
		double Total;
		double Fall;
		double Dry;
	};

	/** One season change: the weather integrals at it and the season (an EAcSeason value) that held before it. */
	struct SnowSeasonFence
	{
		SnowIntegrals At;
		unsigned char SeasonBefore;
	};

	// The part of [From, To] after a record's cursor.
	constexpr double IntegralSpanBetween(double RecordIntegral, double From, double To)
	{
		const double Start = RecordIntegral > From ? RecordIntegral : From;
		return To > Start ? To - Start : 0.0;
	}

	// Fences are in weather-time order. GateForSeason(Season) is the record's settlement gate under that season.
	template <typename GateAccessorType>
	constexpr float AdvanceSnowDepthAcrossFences(float Depth, const SnowIntegrals& Record, const SnowSeasonFence* Fences,
		int FenceCount, const SnowIntegrals& Now, unsigned char CurrentSeason, GateAccessorType GateForSeason)
	{
		SnowIntegrals From = Record;
		for (int Index = 0; Index <= FenceCount; ++Index)
		{
			const bool bLast = Index == FenceCount;
			const SnowIntegrals& To = bLast ? Now : Fences[Index].At;
			const double Total = IntegralSpanBetween(Record.Total, From.Total, To.Total);
			if (Total > 0.0)
			{
				Depth = AdvanceSnowDepthIntegrals(Depth,
					GateForSeason(bLast ? CurrentSeason : Fences[Index].SeasonBefore), static_cast<float>(Total),
					static_cast<float>(IntegralSpanBetween(Record.Fall, From.Fall, To.Fall)),
					static_cast<float>(IntegralSpanBetween(Record.Dry, From.Dry, To.Dry)));
			}
			if (!bLast) { From = Fences[Index].At; }
		}
		return Depth;
	}

	constexpr unsigned long long DynamicHistoryKey(unsigned int BridgeEpoch, unsigned int ObjectId)
	{
		return (static_cast<unsigned long long>(BridgeEpoch) << 32) | ObjectId;
	}

	// The bridge's anim_speed is a persistent animation play-rate field, not a movement-active
	// signal. Forward locomotion lives in the low 16-bit MotionCommand (interpreted walk/backpedal
	// = 0x5, explicit backwards fallback = 0x6, run = 0x7); active strafe/turn command words are
	// packed into aux_cmds. Keep this pure so snow retention and creature-track admission cannot
	// drift back to the stale speed fields.
	constexpr bool IsMovingMotionState(unsigned int AnimState, unsigned int AuxCmds)
	{
		const unsigned int ForwardCmd = AnimState & 0xFFFFu;
		const unsigned int SideCmd = AuxCmds >> 16;
		const unsigned int TurnCmd = AuxCmds & 0xFFFFu;
		return ForwardCmd == 0x5u || ForwardCmd == 0x6u || ForwardCmd == 0x7u ||
			SideCmd != 0u || TurnCmd != 0u;
	}

	constexpr int HistoryTileIndex(int LocalX, int LocalY, int TileSize)
	{
		return LocalY * TileSize + LocalX;
	}

	struct TrailAdmission
	{
		bool bFadeOldest;
		bool bEvictOldestFading;
		bool bAdmitNew;
	};

	// Active limits leave a bounded reserve for visibly fading records. At the hard limit the
	// oldest fading record is evicted, but the new segment is always admitted and gets its own
	// persistence contract.
	constexpr TrailAdmission ResolveTrailAdmission(int ActiveGlobal, int TotalGlobal,
		int ActiveBlock, int TotalBlock, int ActiveGlobalLimit, int HardGlobalLimit,
		int ActiveBlockLimit, int HardBlockLimit)
	{
		return TrailAdmission{
			ActiveGlobal >= ActiveGlobalLimit || ActiveBlock >= ActiveBlockLimit,
			TotalGlobal >= HardGlobalLimit || TotalBlock >= HardBlockLimit,
			true };
	}

	// Session trail replay strength. A segment is stable until the final FadeSeconds of its
	// maximum life; capacity pressure starts the same fade immediately. Negative PressureStart
	// means the record has not been selected for pressure fade.
	constexpr float TrailStrength(double Now, double Born, double PressureStart,
		double MaximumLifeSeconds, double FadeSeconds)
	{
		const double SafeFade = FadeSeconds > 0.0 ? FadeSeconds : 1.0;
		const double NaturalRemaining = MaximumLifeSeconds - (Now > Born ? Now - Born : 0.0);
		float Strength = NaturalRemaining >= SafeFade ? 1.0f
			: Clamp01(static_cast<float>(NaturalRemaining / SafeFade));
		if (PressureStart >= 0.0)
		{
			const double PressureAge = Now > PressureStart ? Now - PressureStart : 0.0;
			const float PressureStrength = Clamp01(static_cast<float>(1.0 - PressureAge / SafeFade));
			Strength = Strength < PressureStrength ? Strength : PressureStrength;
		}
		return Strength;
	}

	// Compile-time fixtures (ADR 0016 P0/P4) -- the offline coverage for the scalar math.
	static_assert(StaticSnowHistory(0.0f, 0.0f) == 0.0f, "no snow and no winter rest stays bare");
	static_assert(StaticSnowHistory(0.0f, 0.6f) == 0.6f, "clear winter rests at the floor");
	static_assert(StaticSnowHistory(0.22f, 0.6f) == 1.0f, "a full snowfall covers past the floor");
	static_assert(StaticSnowHistory(0.11f, 0.0f) == 0.5f, "outside winter only the weather counts");
	static_assert(WetnessTarget(0.0f, 1.0f) == 0.0f, "no rain leaves a surface dry");
	static_assert(WetnessTarget(1.0f, 0.0f) == 0.0f, "a fully sheltered surface never wets");
	static_assert(WetnessTarget(1.0f, 1.0f) == 1.0f, "full rain on open sky fully wets");
	static_assert(ExteriorWallExposure(0.0f, 0.0f, 0.0f, 0.2f) == 0.0f,
		"a sheltered vertical wall stays dry when the outward ACCV probe is also covered");
	static_assert(ExteriorWallExposure(0.0f, 1.0f, 0.0f, 0.2f) == 0.2f,
		"an exterior wall can receive restrained rain when its outward ACCV probe is open");
	static_assert(ExteriorWallExposure(0.0f, 1.0f, 1.0f, 0.2f) == 0.0f,
		"the wall fallback cannot bypass roof coverage on an upward face");
	static_assert(LocalActorSurfaceResponse(true, 0.65f) == 0.0f &&
		LocalActorSnowMode(true, 2) == 0,
		"an enclosed listener suppresses mirrored-actor wetness and snow presentation");
	static_assert(LocalActorSurfaceResponse(false, 0.65f) == 0.65f &&
		LocalActorSnowMode(false, 2) == 2,
		"leaving an enclosure restores the canonical actor response without a delayed history tick");
	static_assert(ApproachAsym(0.0f, 1.0f, 1.0f, WetPerSec, DryPerSec) == 0.125f,
		"wet-up advances at the fast rate");
	static_assert(ApproachAsym(0.0f, 0.2f, 2.0f, WetPerSec, DryPerSec) == 0.2f,
		"a step larger than the gap lands exactly on the target (no overshoot)");
	static_assert(ApproachAsym(0.0f, 1.0f, 1.0f, WetPerSec, DryPerSec) >
		(1.0f - ApproachAsym(1.0f, 0.0f, 1.0f, WetPerSec, DryPerSec)),
		"wet-up is faster than dry-down for the same gap and timestep");
	static_assert(SnowfallRate(0.0f, 0.0f, false, true) == 0.0f,
		"a clear profile does not snow, so melt runs");
	static_assert(SnowfallRate(0.0f, 0.7f, false, true) == 0.0f &&
		SnowfallRate(0.0f, 1.0f, true, true) == 0.0f,
		"cloud coverage and storm capability without precipitation do not snow");
	static_assert(SnowfallRate(1.0f, 1.0f, true, true) > 0.99f,
		"a heavy snow storm profile snows at near-full rate");
	static_assert(SnowfallRate(1.0f, 1.0f, true, false) == 0.0f &&
		SnowfallRate(0.98f, 0.6f, false, false) == 0.0f,
		"rain (a non-snow family) never wakes the global snowfall driver, so a warm-region "
		"storm cannot accumulate depth on a leaky gate-boundary texel (#1074)");
	static_assert(SnowGate(true, false, 0.0f, 0.0f, 1.0f) == 1.0f,
		"open snow-climate base terrain accepts accumulation");
	static_assert(SnowGate(true, true, 0.5f, 0.0f, 0.0f) == 0.0f,
		"baked shelter rejects snow even when both terrain layers are snowy");
	static_assert(SnowGate(false, true, 0.5f, 0.0f, 1.0f) == 0.5f,
		"snow affinity blends across authored terrain boundaries");
	static_assert(SnowGate(true, true, 0.0f, 1.0f, 1.0f) == 0.0f,
		"full road coverage rejects terrain snow");
	static_assert(BilinearControlWeight(0.0f, 1.0f, 0.0f, 1.0f, 0.5f, 0.5f) == 0.5f,
		"snow road clearance reconstructs the authored weight ramp instead of a source-pixel step");
	static_assert(CenteredControlCoordinate(0, 3, 2) < 0.0f &&
		CenteredControlCoordinate(1, 3, 2) == 0.5f &&
		CenteredControlCoordinate(2, 3, 2) > 1.0f,
		"snow gate upsampling addresses destination texel centers across the full source edge");
	static_assert(AdvanceSnowDepth(0.0f, 0.0f, false, 5.0f) == 0.0f,
		"melt cannot drive depth negative");
	static_assert(AdvanceSnowDepth(0.10f, 0.0f, true, 5.0f) < 0.10f,
		"open snow-climate ground melts after snowfall stops");
	static_assert(AdvanceSnowDepthWeighted(0.0f, 1.0f, 0.5f, 1.0f) == AccumPerSec * 0.5f,
		"partial terrain-climate/coverage affinity scales accumulation");
	static_assert(AdvanceSnowDepth(MaxDepth, 1.0f, true, 100.0f) == MaxDepth,
		"accumulation clamps at max depth");
	static_assert(AdvanceSnowDepthIntegrals(0.0f, 0.5f, 10.0f, 2.0f, 0.0f) > 0.0199f &&
		AdvanceSnowDepthIntegrals(0.0f, 0.5f, 10.0f, 2.0f, 0.0f) < 0.0201f,
		"lazy placement history uses its own fractional settlement gate");
	static_assert(AdvanceSnowDepthIntegrals(0.10f, 0.0f, 5.0f, 5.0f, 0.0f) > 0.0799f &&
		AdvanceSnowDepthIntegrals(0.10f, 0.0f, 5.0f, 5.0f, 0.0f) < 0.0801f,
		"a sheltered placement melts even while snow falls elsewhere");
	static_assert(IntegralSpanBetween(10.0, 10.0, 30.0) == 20.0 && IntegralSpanBetween(10.0, 30.0, 45.0) == 15.0,
		"a record older than the fence splits its catch-up at the fence");
	static_assert(IntegralSpanBetween(40.0, 40.0, 30.0) == 0.0 && IntegralSpanBetween(40.0, 30.0, 45.0) == 5.0,
		"a record newer than the fence catches up entirely through the current gate");
	// Season 0 is Default (gate closed in these cases), 1 is Winter (gate open).
	constexpr float FenceTestGate(unsigned char Season) { return Season == 1 ? 1.0f : 0.0f; }
	constexpr SnowSeasonFence WinterOnAt60[] = {{{60.0, 50.0, 10.0}, 0}};
	static_assert(AdvanceSnowDepthAcrossFences(0.0f, SnowIntegrals{0.0, 0.0, 0.0}, WinterOnAt60, 1,
		SnowIntegrals{70.0, 50.0, 20.0}, 1, FenceTestGate) == 0.0f,
		"a storm before Winter came on cannot deposit through the gate Winter opened (#7913)");
	static_assert(AdvanceSnowDepthAcrossFences(0.0f, SnowIntegrals{0.0, 0.0, 0.0}, WinterOnAt60, 1,
		SnowIntegrals{65.0, 55.0, 10.0}, 1, FenceTestGate) > 0.0999f,
		"snow that falls after the change settles through the newly opened gate");
	constexpr SnowSeasonFence WinterOffAt5[] = {{{5.0, 5.0, 0.0}, 1}};
	static_assert(AdvanceSnowDepthAcrossFences(0.0f, SnowIntegrals{0.0, 0.0, 0.0}, WinterOffAt5, 1,
		SnowIntegrals{5.0, 5.0, 0.0}, 0, FenceTestGate) > 0.0999f,
		"the snow that fell while Winter held survives Winter going off (#7913)");
	static_assert(AdvanceSnowDepthAcrossFences(0.0f, SnowIntegrals{0.0, 0.0, 0.0}, WinterOffAt5, 1,
		SnowIntegrals{10.0, 5.0, 5.0}, 0, FenceTestGate) > 0.0799f &&
		AdvanceSnowDepthAcrossFences(0.0f, SnowIntegrals{0.0, 0.0, 0.0}, WinterOffAt5, 1,
		SnowIntegrals{10.0, 5.0, 5.0}, 0, FenceTestGate) < 0.0801f,
		"after Winter goes off, that snow melts through Default's closed gate");
	constexpr SnowSeasonFence OnThenOff[] = {{{10.0, 0.0, 10.0}, 0}, {{15.0, 5.0, 10.0}, 1}};
	static_assert(AdvanceSnowDepthAcrossFences(0.0f, SnowIntegrals{0.0, 0.0, 0.0}, OnThenOff, 2,
		SnowIntegrals{15.0, 5.0, 10.0}, 0, FenceTestGate) > 0.0999f,
		"a record stale across several changes settles each span through its own season");
	static_assert(AdvanceSnowDepthAcrossFences(0.05f, SnowIntegrals{20.0, 5.0, 15.0}, OnThenOff, 2,
		SnowIntegrals{25.0, 5.0, 20.0}, 0, FenceTestGate) == AdvanceSnowDepthIntegrals(0.05f, 0.0f, 5.0f, 0.0f, 5.0f),
		"a record newer than every fence integrates exactly as without fences");
	static_assert(DynamicHistoryKey(1u, 7u) != DynamicHistoryKey(2u, 7u),
		"bridge epoch prevents object-id reuse from inheriting snow history");
	static_assert(!IsMovingMotionState(0x003D0003u, 0u),
		"Ready is idle even though the persistent animation speed is normally nonzero");
	static_assert(IsMovingMotionState(0x003D0005u, 0u) &&
		IsMovingMotionState(0x003D0006u, 0u) &&
		IsMovingMotionState(0x003D0007u, 0u),
		"walk, backpedal, and run commands reduce snow retention");
	static_assert(IsMovingMotionState(0x003D0003u, 0x000F0000u) &&
		IsMovingMotionState(0x003D0003u, 0x0000000Du),
		"active strafe and turn commands count as movement without stale speed fields");
	static_assert(HistoryTileIndex(3, 2, 8) == 19,
		"non-center landblock history addresses its own tile texel");
	static_assert(ResolveTrailAdmission(7680, 7680, 1, 1, 7680, 8192, 240, 256).bFadeOldest &&
		ResolveTrailAdmission(7680, 7680, 1, 1, 7680, 8192, 240, 256).bAdmitNew,
		"trail pressure fades an old record and still admits the new segment");
	static_assert(ResolveTrailAdmission(7680, 8192, 240, 256, 7680, 8192, 240, 256).
		bEvictOldestFading,
		"the hard bound evicts fading history before admitting new history");
	static_assert(TrailStrength(100.0, 100.0, -1.0, 45.0, 45.0) == 1.0f,
		"a fresh trail restores at full strength");
	static_assert(TrailStrength(122.5, 100.0, -1.0, 45.0, 45.0) == 0.5f,
		"trail replay matches the live 45-second compaction decay");
	static_assert(TrailStrength(145.0, 100.0, -1.0, 45.0, 45.0) == 0.0f,
		"fully faded compaction cannot be replayed after a re-anchor");
	static_assert(TrailStrength(160.0, 100.0, 100.0, 900.0, 60.0) == 0.0f,
		"capacity pressure completes the same visible minute fade");
	static_assert(!IsInteriorEnvCell(0u) && !IsInteriorEnvCell(0xCE950032u) &&
		IsInteriorEnvCell(0xCE950100u) && IsInteriorEnvCell(0xCE950142u),
		"only non-zero cell ids with local index >= 0x0100 are interior EnvCells (#8432)");
	static_assert(CoverageSkyExposure(1.0f, 0.5f, 0.0f, 0.0f, 19.5f, 13.0f, 20.5f, true) == 0.0f,
		"an actor standing below a covering roof layer is sheltered");
	static_assert(CoverageSkyExposure(1.0f, 0.5f, 0.0f, 0.0f, 19.5f, 13.0f, 27.0f, true) == 1.0f,
		"an actor standing above the roof layer stays open to the sky");
	static_assert(CoverageSkyExposure(0.0f, 0.0f, 1.0f, 0.8f, 19.5f, 13.0f, 20.5f, true) == 0.0f,
		"the upper roof layer also shelters actors below it");
	static_assert(CoverageSkyExposure(1.0f, 0.5f, 0.0f, 0.0f, 19.5f, 13.0f, 20.5f, false) == 1.0f,
		"coverage without height metadata stays open as in the shader");
	static_assert(IsDynamicActorSheltered(false, 0xCE950142u, 1.0f) &&
		IsDynamicActorSheltered(true, 0xCE950032u, 1.0f) &&
		IsDynamicActorSheltered(false, 0xCE950032u, 0.0f) &&
		!IsDynamicActorSheltered(false, 0xCE950032u, 1.0f),
		"interior EnvCells, enclosed dungeons, and roof-covered exterior spots shelter dynamic actors (#8432)");
	static_assert(InitialDynamicSnowDepth(false, 0xCE950142u, 1.0f, 1.0f, 0.22f) == 0.0f &&
		InitialDynamicSnowDepth(false, 0xCE950032u, 0.0f, 1.0f, 0.22f) == 0.0f &&
		InitialDynamicSnowDepth(false, 0xCE950032u, 1.0f, 1.0f, 0.22f) == DynamicSnowFullDepthM,
		"sheltered actors start dry instead of inheriting terrain snow depth, while exposed actors seed normally");
	static_assert(AdvanceDynamicSnowDepth(0.0f, 1.0f, true, false, 10.0f, 10.0f, 0.0f) == 0.0f,
		"a sheltered NPC standing indoors never accrues snow during snowfall");
	static_assert(AdvanceDynamicSnowDepth(DynamicSnowFullDepthM, 0.0f, true, false, 10.0f, 10.0f, 0.0f) > 0.10f &&
		AdvanceDynamicSnowDepth(DynamicSnowFullDepthM, 0.0f, true, false, 10.0f, 10.0f, 0.0f) < DynamicSnowFullDepthM &&
		AdvanceDynamicSnowDepth(DynamicSnowFullDepthM, 0.0f, true, false, 35.0f, 35.0f, 0.0f) == 0.0f,
		"snow carried indoors from a storm starts fading immediately and clears over tens of seconds");
	static_assert(ResolveDynamicActorWeather(true, true, 0.0f, 1, 0.65f, true).SnowMode == 0 &&
		ResolveDynamicActorWeather(true, true, 0.0f, 1, 0.65f, true).ResponseStrength == 0.0f &&
		ResolveDynamicActorWeather(true, true, 0.0f, 1, 0.65f, true).bUseCoverageHeight,
		"a dry indoor actor forces mode 0 and dry response, never falling back to global SnowCover");
	static_assert(ResolveDynamicActorWeather(true, true, 0.6f, 2, 0.65f, true).SnowMode == 2 &&
		ResolveDynamicActorWeather(true, true, 0.6f, 2, 0.65f, true).ResponseStrength == 0.0f &&
		!ResolveDynamicActorWeather(true, true, 0.6f, 2, 0.65f, true).bUseCoverageHeight,
		"a sheltered actor carrying storm snow stays dry and lets the carried dusting fade visibly indoors");
	static_assert(ResolveDynamicActorWeather(true, false, 0.8f, 2, 0.65f, true).SnowMode == 2 &&
		ResolveDynamicActorWeather(true, false, 0.8f, 2, 0.65f, true).ResponseStrength == 0.65f &&
		ResolveDynamicActorWeather(true, false, 0.8f, 2, 0.65f, true).bUseCoverageHeight,
		"an exposed outdoor actor keeps its full outdoor response and landblock coverage");
}
