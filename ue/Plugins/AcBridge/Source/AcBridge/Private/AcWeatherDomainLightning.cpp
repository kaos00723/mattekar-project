// Storm lightning and thunder scheduling for UAcWeatherDomain: procedural branching bolts,
// directional cloud illumination, directional scene flash light, and the bounded thunder-trigger
// queue UAcAudioDomain drains (#8958).

#include "AcWeatherDomain.h"
#include "AcWeatherDomainInternal.h"

#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcFrameContext.h"
#include "AcLightningBoltMesh.h"
#include "AcLightingController.h"
#include "AcScreenshot.h"
#include "AcWorldStreamer.h"
#include "Util/AcWeatherMath.h"
#include "ac_bridge_protocol.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/OutputDevice.h"
#include "ProceduralMeshComponent.h"

static TAutoConsoleVariable<int32> CVarLightning(TEXT("ac.weather.Lightning"), 1,
	TEXT("Enable deterministic storm lightning and thunder."));
static TAutoConsoleVariable<int32> CVarForceLightning(TEXT("ac.weather.ForceLightning"), 0,
	TEXT("Set 0->1 to trigger one lightning/thunder event; return to 0 to re-arm."));
static TAutoConsoleVariable<int32> CVarForceLightningType(TEXT("ac.weather.ForceLightningType"), -1,
	TEXT("Force storm lightning strike type (-1 = auto mix, 0 = cloud-to-ground fork, 1 = intracloud spider sheet)."));
static TAutoConsoleVariable<float> CVarLightningBoltBrightness(TEXT("ac.weather.LightningBoltBrightness"), 12.0f,
	TEXT("HDR emissive brightness multiplier for procedural storm lightning bolt ribbons (#8958)."));
static TAutoConsoleVariable<int32> CVarCaptureNextLightning(TEXT("ac.weather.CaptureNextLightning"), 0,
	TEXT("Capture the next rendered lightning frame at strike peak for verification (0 = off, 1 = armed)."));
// The strike's SCENE light: a transient, shadowless directional light aimed from the bolt's
// azimuth/elevation (#8958) so wet terrain, ocean, trees, buildings, and distant hills catch
// directional cool blue-white flash light from the strike's side of the sky. Measured in lux
// (same units as ac.SunLux = 400); scaled down gently at night so night flashes read dramatically
// without blowing out auto-exposure. Reduced-flash accessibility scales 0.2x on top.
static TAutoConsoleVariable<float> CVarLightningSceneIntensity(
	TEXT("ac.weather.LightningSceneIntensity"), 180.0f,
	TEXT("Lightning strike scene-light peak illuminance in lux (day storm reference; scaled at night).\n")
	TEXT("180 (default) visibly flashes wet terrain, trees, buildings, and water from the strike's\n")
	TEXT("direction at day, dusk, and night. Reduced flashes scale 0.2x."));

static bool ResolveStrikeCamera(const UAcBridgeSubsystem* Subsystem, const UWorld* World,
	FVector& OutLocation, FVector& OutForward)
{
	if (World)
	{
		if (const APlayerController* Pc = World->GetFirstPlayerController())
		{
			if (const APlayerCameraManager* CamMgr = Pc->PlayerCameraManager)
			{
				OutLocation = CamMgr->GetCameraLocation();
				OutForward = CamMgr->GetCameraRotation().Vector();
				return true;
			}
		}
	}
	if (const AActor* Camera = Subsystem ? Subsystem->GetFollowCameraActor() : nullptr)
	{
		OutLocation = Camera->GetActorLocation();
		OutForward = Camera->GetActorForwardVector();
		return true;
	}
	return false;
}

static void RunTriggerLightningCommand(const TArray<FString>& Args, UWorld* World, FOutputDevice& Output)
{
	const UAcBridgeSubsystem* Bridge = World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
	UAcWeatherDomain* Weather = Bridge ? Bridge->GetDomain<UAcWeatherDomain>() : nullptr;
	if (!Weather)
	{
		Output.Log(TEXT("ac.weather.TriggerLightning: no active UAcWeatherDomain in this world."));
		return;
	}
	int32 ForcedType = -1;
	if (!Args.IsEmpty())
	{
		const FString& Arg = Args[0];
		if (Arg.Equals(TEXT("0")) || Arg.Equals(TEXT("cg"), ESearchCase::IgnoreCase) ||
			Arg.Equals(TEXT("fork"), ESearchCase::IgnoreCase))
		{
			ForcedType = 0;
		}
		else if (Arg.Equals(TEXT("1")) || Arg.Equals(TEXT("sheet"), ESearchCase::IgnoreCase) ||
			Arg.Equals(TEXT("intracloud"), ESearchCase::IgnoreCase) ||
			Arg.Equals(TEXT("spider"), ESearchCase::IgnoreCase))
		{
			ForcedType = 1;
		}
	}
	if (Weather->RequestManualLightningStrike(ForcedType))
	{
		Output.Logf(TEXT("ac.weather.TriggerLightning: queued strike (type=%d)"), ForcedType);
	}
	else
	{
		Output.Log(TEXT("ac.weather.TriggerLightning: lightning is currently disabled (weather off or snow climate)."));
	}
}

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GAcWeatherTriggerLightningCmd(
	TEXT("ac.weather.TriggerLightning"),
	TEXT("Trigger one forward-framed storm lightning strike immediately. Optional arg: cg|fork|0 or sheet|spider|1."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&RunTriggerLightningCommand));

bool UAcWeatherDomain::RequestManualLightningStrike(int32 ForcedType)
{
	if (!bLightningActive)
	{
		return false;
	}
	bManualLightningRequested = true;
	ManualLightningForcedType = ForcedType;
	return true;
}

void UAcWeatherDomain::ClearLightningBolt()
{
	LightningCloudCoreIntensity = 0.0f;
	LightningCloudWideIntensity = 0.0f;
	if (bLightningBoltVisible && LightningBoltMesh)
	{
		LightningBoltMesh->SetVisibility(false);
		LightningBoltMesh->ClearMeshSection(0);
	}
	bLightningBoltVisible = false;
}

void UAcWeatherDomain::DrainThunderTriggers(TArray<FAcThunderTrigger>& Out)
{
	Out.Append(ThunderTriggers);
	ThunderTriggers.Reset();
}

void UAcWeatherDomain::EnqueueThunder(float StrikeSeconds, float DueSeconds, float DistanceMeters, float Exposure,
	bool bReduced, bool bIntracloud, uint32 Epoch)
{
	// One record per strike. Bounded: because Audio drains the queue EVERY frame and at most two strikes
	// occur per Weather tick (a scheduled flash + a forced one), the queue never approaches kThunderQueueCap
	// in-spec. An overflow is therefore a real anomaly -- count + log it and drop the NEW record (never
	// drop-oldest silently), so the "exactly once, no loss" guarantee holds in-spec and a violation is loud.
	if (ThunderTriggers.Num() >= kThunderQueueCap)
	{
		++ThunderOverflowCount;
		UE_LOG(LogAcWeather, Warning,
			TEXT("[weather] thunder trigger queue overflow (cap=%d, pending=%d) -- dropping a strike (ANOMALY: should never occur in-spec)"),
			kThunderQueueCap, ThunderTriggers.Num());
		return;
	}
	FAcThunderTrigger Rec;
	Rec.StrikeSeconds = StrikeSeconds;
	Rec.DueSeconds = DueSeconds;
	Rec.DistanceMeters = DistanceMeters;
	Rec.Exposure = Exposure;
	Rec.bReduced = bReduced;
	Rec.bIntracloud = bIntracloud;
	Rec.Seq = ++ThunderTriggerSeq; // monotonic, exactly-once
	Rec.Epoch = Epoch;
	ThunderTriggers.Add(Rec);
}

void UAcWeatherDomain::TriggerLightning(const FAcFrameContextV2& Ctx, const FVector& CameraLocation,
	const FVector& CameraForward, bool bReduced, uint32 WeatherEpoch, bool bForced, int32 ForcedTypeOverride)
{
	const uint32 StrikeIndex = LightningEventIndex++;
	const uint32 Seed = AcWeatherMath::Mix32(WeatherEpoch ^ (StrikeIndex * 0x9e3779b9u) ^ 0x4c544e47u);
	LightningStrikeSeed = Seed;

	const int32 TypeChoice = ForcedTypeOverride >= 0
		? ForcedTypeOverride
		: CVarForceLightningType.GetValueOnGameThread();
	const float KindRoll = AcWeatherMath::LightningUnit(WeatherEpoch, StrikeIndex, 0x4b494e44u);
	const EAcLightningStrikeKind Kind = (TypeChoice == 0)
		? EAcLightningStrikeKind::CloudToGround
		: ((TypeChoice == 1)
			? EAcLightningStrikeKind::Intracloud
			: (KindRoll < 0.65f ? EAcLightningStrikeKind::CloudToGround : EAcLightningStrikeKind::Intracloud));
	LightningStrikeKind = static_cast<uint8>(Kind);

	LightningDuration = AcLightningBolt::StrikeDurationSeconds(Seed, bReduced, Kind);
	LightningRemaining = LightningDuration;
	LightningDistanceMeters = AcWeatherMath::LightningDistanceMeters(WeatherEpoch, StrikeIndex);
	const float DistUnit = FMath::Clamp((LightningDistanceMeters - 300.0f) / 1100.0f, 0.0f, 1.0f);

	// Camera-aware azimuth: forced strikes always frame cleanly in front of the player;
	// natural storm strikes bias ~75% into the forward view so players regularly witness bolts
	// while keeping ~25% all-around for peripheral sky drama.
	FVector2D Forward2D(CameraForward.X, CameraForward.Y);
	if (Forward2D.SizeSquared() < 1e-4)
	{
		Forward2D = FVector2D(1.0, 0.0);
	}
	else
	{
		Forward2D.Normalize();
	}
	const float BaseYawRad = FMath::Atan2(static_cast<float>(Forward2D.Y), static_cast<float>(Forward2D.X));
	const float ForwardRoll = AcWeatherMath::LightningUnit(WeatherEpoch, StrikeIndex, 0x46564f57u);
	const float AzimuthRoll = AcWeatherMath::LightningUnit(WeatherEpoch, StrikeIndex, 0x415a494du);
	float AzimuthRad = 0.0f;
	if (bForced)
	{
		AzimuthRad = BaseYawRad + (AzimuthRoll * 2.0f - 1.0f) * FMath::DegreesToRadians(32.0f);
	}
	else if (ForwardRoll < 0.75f)
	{
		AzimuthRad = BaseYawRad + (AzimuthRoll * 2.0f - 1.0f) * FMath::DegreesToRadians(72.0f);
	}
	else
	{
		AzimuthRad = AzimuthRoll * (2.0f * PI);
	}
	const FVector2D StrikeDir2D(FMath::Cos(AzimuthRad), FMath::Sin(AzimuthRad));
	const FVector2D Perp2D(-StrikeDir2D.Y, StrikeDir2D.X);

	// Aim the directional scene flash light FROM the bolt's bearing downward across the landscape
	// so wet terrain, trees, buildings, water, and distant ridges catch directional rim light.
	if (LightningLight)
	{
		const float ElevRad = FMath::DegreesToRadians(Kind == EAcLightningStrikeKind::Intracloud ? 48.0f : 28.0f);
		const float CosElev = FMath::Cos(ElevRad);
		const float SinElev = FMath::Sin(ElevRad);
		const FVector TravelDir(-StrikeDir2D.X * CosElev, -StrikeDir2D.Y * CosElev, -SinElev);
		LightningLight->SetWorldRotation(TravelDir.Rotation());
	}

	const UWorld* World = Ctx.World ? Ctx.World : (Subsystem ? Subsystem->GetWorld() : nullptr);
	const FIntVector Origin = World ? World->OriginLocation : FIntVector::ZeroValue;
	LightningWorldOrigin = Origin;

	const float CloudBottomCm = FMath::Max(160000.0f, CloudFieldState.LayerBottomKm * 100000.0f);
	const float CloudHeightCm = FMath::Max(200000.0f, CloudFieldState.LayerHeightKm * 100000.0f);
	const float AltRoll = AcWeatherMath::LightningUnit(WeatherEpoch, StrikeIndex, 0x414c5449u);
	const float SpanRoll = AcWeatherMath::LightningUnit(WeatherEpoch, StrikeIndex, 0x5350414eu);
	const float SlopeRoll = AcWeatherMath::LightningUnit(WeatherEpoch, StrikeIndex, 0x534c4f50u);

	FVector BoltStartWorld = FVector::ZeroVector;
	if (Kind == EAcLightningStrikeKind::CloudToGround)
	{
		// Place bolts across the mid-to-far storm vista (4.5-12 km natural, 8-11.5 km forced) so
		// the 2.3 km cloud underside sits at ~11-18 deg elevation -- inside the normal gameplay
		// viewport -- letting players see the bolt visibly erupt out of the glowing cloud belly.
		const float HorizontalRangeCm = bForced
			? FMath::Lerp(600000.0f, 1100000.0f, DistUnit)
			: FMath::Lerp(450000.0f, 1250000.0f, DistUnit);
		const FVector TouchdownXY(
			CameraLocation.X + StrikeDir2D.X * HorizontalRangeCm,
			CameraLocation.Y + StrikeDir2D.Y * HorizontalRangeCm,
			0.0);
		double TouchdownZ = CameraLocation.Z - 4000.0;
		if (const UAcWorldStreamer* Streamer = Subsystem ? Subsystem->GetDomain<UAcWorldStreamer>() : nullptr)
		{
			const FVector AbsPoint = TouchdownXY + FVector(Origin);
			float GroundHeightCm = 0.0f;
			if (Streamer->GetTerrainHeightAtAcCm(AbsPoint.X, -AbsPoint.Y, GroundHeightCm))
			{
				TouchdownZ = static_cast<double>(GroundHeightCm) - static_cast<double>(Origin.Z);
			}
		}
		// Never plunge beneath sea level (water surface sits at absolute Z = 0).
		TouchdownZ = FMath::Max(TouchdownZ, -static_cast<double>(Origin.Z));

		const double BoltTopZ = FMath::Max(
			static_cast<double>(CloudBottomCm) + static_cast<double>(CloudHeightCm) * (0.02 + static_cast<double>(AltRoll) * 0.06),
			TouchdownZ + 90000.0);
		// Give the upper trunk a natural lean across the storm cell.
		const double RootLeanCm = (SpanRoll * 2.0f - 1.0f) * 65000.0;
		const double RootDepthCm = (SlopeRoll * 2.0f - 1.0f) * 35000.0;
		BoltStartWorld = FVector(
			TouchdownXY.X + Perp2D.X * RootLeanCm + StrikeDir2D.X * RootDepthCm,
			TouchdownXY.Y + Perp2D.Y * RootLeanCm + StrikeDir2D.Y * RootDepthCm,
			BoltTopZ);
		// Anchor the volumetric cloud flash inside the storm belly above the bolt entry point.
		LightningCloudAnchorWorld = BoltStartWorld + FVector(0.0, 0.0, static_cast<double>(CloudHeightCm) * 0.05);
		LightningEndAnchorWorld = FVector(TouchdownXY.X, TouchdownXY.Y, TouchdownZ);
		LightningFlashAxisKm = FVector(0.0, 0.0, 2.8);
	}
	else
	{
		// Intracloud spider lightning: wide branching horizontal/diagonal channels crawling
		// inside the lower storm deck (3-24% of CloudHeightCm above CloudBottomCm) at 8.5-12.5 km
		// so players see spider arcs threading the glowing clouds directly in normal forward view.
		const float HorizontalRangeCm = bForced
			? FMath::Lerp(850000.0f, 1150000.0f, DistUnit)
			: FMath::Lerp(750000.0f, 1300000.0f, DistUnit);
		const float SpanCm = FMath::Lerp(320000.0f, 560000.0f, SpanRoll);
		const double SpanSign = (Seed & 1u) != 0u ? 1.0 : -1.0;
		const double CenterX = CameraLocation.X + StrikeDir2D.X * HorizontalRangeCm;
		const double CenterY = CameraLocation.Y + StrikeDir2D.Y * HorizontalRangeCm;
		const double MinCloudAltZ = static_cast<double>(CloudBottomCm) + static_cast<double>(CloudHeightCm) * 0.03;
		const double MaxCloudAltZ = static_cast<double>(CloudBottomCm) + static_cast<double>(CloudHeightCm) * 0.24;
		const double BaseAltZ = FMath::Lerp(MinCloudAltZ,
			static_cast<double>(CloudBottomCm) + static_cast<double>(CloudHeightCm) * 0.14,
			static_cast<double>(AltRoll));
		const double EndAltZ = FMath::Clamp(
			BaseAltZ + (static_cast<double>(SlopeRoll) * 2.0 - 1.0) * static_cast<double>(CloudHeightCm) * 0.08,
			MinCloudAltZ, MaxCloudAltZ);

		BoltStartWorld = FVector(
			CenterX - Perp2D.X * (SpanCm * 0.46 * SpanSign),
			CenterY - Perp2D.Y * (SpanCm * 0.46 * SpanSign),
			BaseAltZ);
		LightningEndAnchorWorld = FVector(
			CenterX + Perp2D.X * (SpanCm * 0.54 * SpanSign) + StrikeDir2D.X * (SpanCm * 0.16),
			CenterY + Perp2D.Y * (SpanCm * 0.54 * SpanSign) + StrikeDir2D.Y * (SpanCm * 0.16),
			EndAltZ);
		LightningCloudAnchorWorld = BoltStartWorld + FVector(0.0, 0.0, static_cast<double>(CloudHeightCm) * 0.04);

		const FVector AxisKm = (LightningEndAnchorWorld - BoltStartWorld) * 0.00001;
		LightningFlashAxisKm = FVector(AxisKm.X, AxisKm.Y, 3.8);
	}

	LightningStrikeOffsetCm = LightningCloudAnchorWorld - CameraLocation;

	// Build local-space ribbon geometry anchored at BoltStartWorld so FVector3f
	// mesh vertices stay near zero with full float precision and tight frustum bounds.
	if (LightningBoltMesh)
	{
		FAcLightningBoltGeometry Geometry;
		AcLightningBolt::BuildBoltGeometry(
			FVector::ZeroVector,
			LightningEndAnchorWorld - BoltStartWorld,
			CameraLocation - BoltStartWorld,
			Kind, Seed, Geometry);
		if (!Geometry.Vertices.IsEmpty() && !Geometry.Triangles.IsEmpty())
		{
			LightningBoltMesh->SetWorldLocation(BoltStartWorld);
			LightningBoltMesh->CreateMeshSection_LinearColor(
				0, Geometry.Vertices, Geometry.Triangles,
				TArray<FVector>(), Geometry.UVs, Geometry.Colors,
				TArray<FProcMeshTangent>(), false);
			if (LightningBoltMID)
			{
				LightningBoltMesh->SetMaterial(0, LightningBoltMID);
			}
			LightningBoltMesh->SetVisibility(true);
			bLightningBoltVisible = true;
		}
	}

	// PR-F: schedule the thunder by ENQUEUEING a record (Due time = now + perceptual arrival delay).
	const bool bIntracloud = Kind == EAcLightningStrikeKind::Intracloud;
	const float Delay = AcLightningBolt::ThunderArrivalDelaySeconds(LightningDistanceMeters, bIntracloud);
	EnqueueThunder(WeatherClock, WeatherClock + Delay, LightningDistanceMeters, FMath::Max(0.18f, 1.0f - ShelterAmount),
		bReduced, bIntracloud, WeatherEpoch);

	if (CVarCaptureNextLightning.GetValueOnGameThread() != 0)
	{
		// Match the console priority used to arm the diagnostic; SetByCode is lower
		// priority and would leave a command-line/console value stuck at one.
		CVarCaptureNextLightning.AsVariable()->Set(0, ECVF_SetByConsole);
		bLightningCapturePending = true;
		bLightningCaptureReduced = bReduced;
	}
}

void UAcWeatherDomain::UpdateLightning(const FAcFrameContextV2& Ctx, const FAcWeatherProfile& Profile, float Dt)
{
	const bool bForcedState = AcWeatherDomainInternal::CVarForceState.GetValueOnGameThread() >= 0 &&
		AcWeatherDomainInternal::CVarWeatherEnabled.GetValueOnGameThread() != 0 && EffectiveQuality() > 0;
	const bool bEffectsEnabled = AcWeatherDomainInternal::CVarWeatherEnabled.GetValueOnGameThread() != 0 &&
		((Ctx.Frame->weather.flags & AC_WEATHER_ENABLED) != 0 || bForcedState) && EffectiveQuality() > 0 &&
		CVarLightning.GetValueOnGameThread() != 0;
	// Snowstorms do not flash, including views through snow-region shelters.
	// Use the resolved family too so forced snow in a warm biome behaves the same,
	// while explicitly forced non-snow precipitation (such as the Lighting Menu Storm preset
	// during Winter or on a snow ridge) still allows storm lightning to audition cleanly.
	const bool bForcedNonSnowPrecip = CurrentPrecipitation == EAcEnvironmentPrecipitationFamilyV1::Rain ||
		CurrentPrecipitation == EAcEnvironmentPrecipitationFamilyV1::Dust ||
		CurrentPrecipitation == EAcEnvironmentPrecipitationFamilyV1::Ash;
	const bool bLightningEnabled = bEffectsEnabled &&
		(!bPlayerRegionSnowClimate || bForcedNonSnowPrecip) &&
		CurrentPrecipitation != EAcEnvironmentPrecipitationFamilyV1::Snow;
	bLightningActive = bLightningEnabled; // PR-F: audio owner cancels in-flight thunder when this drops
	if (!bLightningEnabled)
	{
		LightningRemaining = 0.0f;
		LightningDuration = 0.0f;
		LightningEnvelope = 0.0f;
		bManualLightningRequested = false;
		bLightningCapturePending = false;
		ClearLightningBolt();
		if (LightningLight) { LightningLight->SetIntensity(0.0f); }
	}
	const bool bStorm = Profile.bStormCapable && Profile.RainIntensity > 0.01f &&
		bLightningEnabled;
	const bool bEpochChanged = Ctx.Frame->weather.weather_epoch != LastWeatherEpoch;
	if (bEpochChanged)
	{
		LightningEventIndex = 0;
		LightningScheduleIndex = 0;
		NextLightningSeconds = 0.0f;
		bStormActiveLastFrame = false;
		// PR-F: drop any thunder triggers scheduled under the old epoch (a reload changed the soundscape).
		// The consumer also epoch-guards, but clearing here keeps the producer queue coherent. Seq resets
		// with the queue (monotonic within an epoch); the forced-strike floor re-allows immediately.
		ThunderTriggers.Reset();
		ThunderTriggerSeq = 0;
		LastForcedLightningSeconds = -1000.0f;
	}

	const UWorld* World = Ctx.World ? Ctx.World : (Subsystem ? Subsystem->GetWorld() : nullptr);
	if ((LightningRemaining > 0.0f || bLightningBoltVisible) && World && World->OriginLocation != LightningWorldOrigin)
	{
		// World-origin rebase mid-strike: end the active visual strike so neither the stationary
		// bolt mesh nor the origin-relative cloud flash anchor jumps to stale coordinates.
		LightningRemaining = 0.0f;
		LightningDuration = 0.0f;
		LightningEnvelope = 0.0f;
		bLightningCapturePending = false;
		ClearLightningBolt();
		if (LightningLight) { LightningLight->SetIntensity(0.0f); }
	}

	if (!bStorm)
	{
		NextLightningSeconds = 0.0f;
		bStormActiveLastFrame = false;
	}
	else if (!bStormActiveLastFrame || NextLightningSeconds <= 0.0f)
	{
		NextLightningSeconds = WeatherClock + AcWeatherMath::LightningIntervalSeconds(
			Ctx.Frame->weather.weather_epoch, LightningScheduleIndex++);
		bStormActiveLastFrame = true;
	}
	else if (WeatherClock >= NextLightningSeconds)
	{
		FVector CamLoc, CamFwd;
		if (ResolveStrikeCamera(Subsystem, World, CamLoc, CamFwd))
		{
			TriggerLightning(Ctx, CamLoc, CamFwd, EffectiveReducedFlashes(),
				Ctx.Frame->weather.weather_epoch, false, -1);
		}
		// Schedule from the actual flash rather than adding a stale deadline. A storm
		// that starts after a long clear spell can never emit a catch-up burst.
		NextLightningSeconds = WeatherClock + AcWeatherMath::LightningIntervalSeconds(
			Ctx.Frame->weather.weather_epoch, LightningScheduleIndex++);
	}

	const bool bForceLightning = CVarForceLightning.GetValueOnGameThread() != 0;
	// A capture armed on the process command line must survive initial world
	// realization; otherwise it records the first mostly-empty mirror frame.
	const bool bCaptureReady = CVarCaptureNextLightning.GetValueOnGameThread() == 0 ||
		WeatherClock >= 8.0f;
	// PR-F: rate-limit forced strikes so the thunder in-flight cap mathematically holds.
	const bool bForcedIntervalOk = (WeatherClock - LastForcedLightningSeconds) >= kMinForcedLightningInterval;
	if (bManualLightningRequested && bLightningEnabled && bForcedIntervalOk)
	{
		FVector CamLoc, CamFwd;
		if (ResolveStrikeCamera(Subsystem, World, CamLoc, CamFwd))
		{
			TriggerLightning(Ctx, CamLoc, CamFwd, EffectiveReducedFlashes(),
				Ctx.Frame->weather.weather_epoch, true, ManualLightningForcedType);
			LastForcedLightningSeconds = WeatherClock;
		}
		bManualLightningRequested = false;
		ManualLightningForcedType = -1;
	}
	else if (bForceLightning && !bForceLightningConsumed && bLightningEnabled && bCaptureReady && bForcedIntervalOk)
	{
		FVector CamLoc, CamFwd;
		if (ResolveStrikeCamera(Subsystem, World, CamLoc, CamFwd))
		{
			TriggerLightning(Ctx, CamLoc, CamFwd, EffectiveReducedFlashes(),
				Ctx.Frame->weather.weather_epoch, true, -1);
		}
		LastForcedLightningSeconds = WeatherClock;
		bForceLightningConsumed = true;
	}
	else if (!bForceLightning)
	{
		bForceLightningConsumed = false;
	}

	if (LightningRemaining > 0.0f && LightningDuration > 0.001f)
	{
		const float Elapsed = FMath::Max(0.0f, LightningDuration - LightningRemaining);
		const bool bReduced = EffectiveReducedFlashes();
		const EAcLightningStrikeKind Kind = static_cast<EAcLightningStrikeKind>(LightningStrikeKind);
		const FAcLightningEnvelopeSample Sample = AcLightningBolt::EvaluateEnvelope(
			Elapsed, LightningDuration, LightningStrikeSeed, bReduced, Kind);

		LightningEnvelope = Sample.GroundFlashIntensity;
		LightningCloudCoreIntensity = Sample.CloudCoreIntensity;
		LightningCloudWideIntensity = Sample.CloudWideIntensity;

		if (LightningBoltMID && bLightningBoltVisible)
		{
			const float Brightness = FMath::Max(0.0f, CVarLightningBoltBrightness.GetValueOnGameThread());
			LightningBoltMID->SetScalarParameterValue(TEXT("BoltProgress"), Sample.BoltProgress);
			LightningBoltMID->SetScalarParameterValue(TEXT("CoreIntensity"), Sample.CoreIntensity);
			LightningBoltMID->SetScalarParameterValue(TEXT("BranchIntensity"), Sample.BranchIntensity);
			LightningBoltMID->SetScalarParameterValue(TEXT("Afterglow"), Sample.Afterglow);
			LightningBoltMID->SetScalarParameterValue(TEXT("ImpactIntensity"), Sample.ImpactIntensity);
			LightningBoltMID->SetScalarParameterValue(TEXT("Brightness"), Brightness);
		}
		if (LightningLight)
		{
			if (Ctx.WorldPresentation().bSuppressOverworld)
			{
				LightningLight->SetIntensity(0.0f);
			}
			else
			{
				const float LocalExposure = 1.0f - ShelterAmount;
				const float SceneLux = FMath::Max(0.0f,
					CVarLightningSceneIntensity.GetValueOnGameThread());
				const float Night = FMath::Clamp(UAcLightingController::GetNightBlend(), 0.0f, 1.0f);
				const float NightScale = FMath::Lerp(1.0f, 0.42f, Night);
				const float DistUnit = FMath::Clamp((LightningDistanceMeters - 300.0f) / 1100.0f, 0.0f, 1.0f);
				const float DistanceScale = FMath::Lerp(1.25f, 0.50f, DistUnit);
				const float KindScale = (Kind == EAcLightningStrikeKind::Intracloud) ? 0.58f : 1.0f;
				LightningLight->SetIntensity(Sample.GroundFlashIntensity * LocalExposure *
					SceneLux * NightScale * DistanceScale * KindScale * (bReduced ? 0.2f : 1.0f));
			}
		}

		// Capture once the stepped leader reaches the peak return stroke (not frame 0 before reveal).
		if (bLightningCapturePending)
		{
			const float Phase = Elapsed / LightningDuration;
			const float PeakPhase = bLightningCaptureReduced
				? 0.45f
				: (Kind == EAcLightningStrikeKind::Intracloud ? 0.17f : 0.11f);
			if (Phase >= PeakPhase || Sample.CoreIntensity >= 0.85f)
			{
				bLightningCapturePending = false;
				if (const AcScreenshot::FMode* Mode = AcScreenshot::FindMode(TEXT("ui")))
				{
					const TCHAR* Stem = bLightningCaptureReduced
						? TEXT("adr0015_p7_lightning_reduced") : TEXT("adr0015_p7_lightning_full");
					UE_LOG(LogAcWeather, Display, TEXT("AC weather: lightning verification capture -> %s"),
						*AcScreenshot::Request(*Mode, Stem));
				}
			}
		}

		LightningRemaining = FMath::Max(0.0f, LightningRemaining - Dt);
		if (LightningRemaining <= 0.0f)
		{
			ClearLightningBolt();
		}
	}
	else
	{
		LightningEnvelope = 0.0f;
		LightningCloudCoreIntensity = 0.0f;
		LightningCloudWideIntensity = 0.0f;
		if (bLightningBoltVisible)
		{
			ClearLightningBolt();
		}
		if (LightningLight)
		{
			LightningLight->SetIntensity(0.0f);
		}
	}
	// PR-F: thunder is no longer rendered here. TriggerLightning enqueues a trigger record (with its due
	// time = strike + distance delay); UAcAudioDomain drains the queue and renders each thunder at its due
	// time on the Weather bus. The scheduling (which strike, when) stays here; only the rendering moved.
}
