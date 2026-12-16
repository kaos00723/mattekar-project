#include "AcSurfaceResponseInternal.h"
#include "AcSurfaceResponseDomain.h"
#include "AcAssetLibrary.h"
#include "AcEffectsDomain.h"
#include "AcWorldStreamer.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSurfaceResponseQualityPolicyTest,
	"Mattekar.Environment.SurfaceResponse.QualityPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSurfaceResponseQualityPolicyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using AcSurfaceResponsePrivate::FQualityPolicy;

	const FQualityPolicy PlayerOff = FQualityPolicy::Resolve(false, true, 3);
	TestFalse(TEXT("player Surface Detail off disables response"), PlayerOff.bEnabled);
	TestEqual(TEXT("player off resolves tier zero"), PlayerOff.Tier, 0);

	const FQualityPolicy DiagnosticOff = FQualityPolicy::Resolve(true, false, 3);
	TestFalse(TEXT("diagnostic gate can force response off"), DiagnosticOff.bEnabled);
	TestEqual(TEXT("diagnostic off resolves shader tier zero"), DiagnosticOff.Tier, 0);

	const FQualityPolicy WeatherOff = FQualityPolicy::Resolve(true, true, 0);
	TestFalse(TEXT("Weather Effects off disables surface response"), WeatherOff.bEnabled);
	TestFalse(TEXT("Weather Off disables winter footprints"), WeatherOff.bWinterFootprints);
	TestFalse(TEXT("Weather Off releases Ultra contact demand"),
		WeatherOff.ShouldHoldContactDemand(true));
	TestFalse(TEXT("Weather Off releases Winter footprint contact demand"),
		WeatherOff.ShouldHoldContactDemand(true, true));

	const FQualityPolicy Low = FQualityPolicy::Resolve(true, true, 1);
	TestTrue(TEXT("Low keeps basic surface response"), Low.bEnabled);
	TestFalse(TEXT("Low has no rain impacts"), Low.bRainImpacts);
	TestFalse(TEXT("Low has no ground buffer"), Low.bGroundBuffer);
	TestFalse(TEXT("Low has no tracks or displacement"), Low.bTracksAndDisplacement);
	TestTrue(TEXT("Low enables winter footprints"), Low.bWinterFootprints);
	TestFalse(TEXT("Low holds no contact demand outside Winter"),
		Low.ShouldHoldContactDemand(true, false));
	TestTrue(TEXT("Low holds contact demand when Winter footprints are active"),
		Low.ShouldHoldContactDemand(true, true));
	TestEqual(TEXT("Low resolves shader tier one"), Low.Tier, 1);
	TestEqual(TEXT("Low uses the flat history gate without an active buffer"),
		AcSurfaceResponsePrivate::SelectSnowSettlementGate(false, 0.0f, 0.75f), 0.75f);

	const FQualityPolicy High = FQualityPolicy::Resolve(true, true, 2);
	TestTrue(TEXT("High enables rain impacts"), High.bRainImpacts);
	TestTrue(TEXT("High enables the standard ground buffer"), High.bGroundBuffer);
	TestFalse(TEXT("High excludes tracks and displacement"), High.bTracksAndDisplacement);
	TestTrue(TEXT("High enables winter footprints without waking Ultra tracks"), High.bWinterFootprints);
	TestFalse(TEXT("High holds no contact demand outside Winter"),
		High.ShouldHoldContactDemand(true, false));
	TestTrue(TEXT("High holds contact demand when Winter footprints are active"),
		High.ShouldHoldContactDemand(true, true));
	TestEqual(TEXT("High resolves shader tier two"), High.Tier, 2);

	const FQualityPolicy Ultra = FQualityPolicy::Resolve(true, true, 3);
	TestTrue(TEXT("Ultra enables rain impacts"), Ultra.bRainImpacts);
	TestTrue(TEXT("Ultra enables the ground buffer"), Ultra.bGroundBuffer);
	TestTrue(TEXT("Ultra enables tracks and displacement"),
		Ultra.bTracksAndDisplacement);
	TestTrue(TEXT("Ultra enables winter footprints"), Ultra.bWinterFootprints);
	TestEqual(TEXT("Ultra resolves shader tier three"), Ultra.Tier, 3);
	TestTrue(TEXT("Ultra holds contact demand only with a valid frame context"),
		Ultra.ShouldHoldContactDemand(true));
	TestFalse(TEXT("out-of-world Ultra releases contact demand"),
		Ultra.ShouldHoldContactDemand(false));
	const auto FrameValid = [](bool bPresentationCoherent, bool bWorldCoherent,
		bool bWeatherValid, bool bCoverageValid)
	{
		return AcSurfaceResponsePrivate::IsShaderFrameContextValid(
			true, true, true, bPresentationCoherent, bWorldCoherent,
			true, true, bWeatherValid, bCoverageValid);
	};
	TestTrue(TEXT("coherent weather and coverage admit the selected shader tier"),
		FrameValid(true, true, true, true));
	TestFalse(TEXT("incoherent presentation forces the shader tier dry"),
		FrameValid(false, true, true, true));
	TestFalse(TEXT("incoherent world context forces the shader tier dry"),
		FrameValid(true, false, true, true));
	TestFalse(TEXT("invalid weather forces the shader tier dry"),
		FrameValid(true, true, false, true));
	TestFalse(TEXT("invalid coverage forces the shader tier dry"),
		FrameValid(true, true, true, false));
	TestEqual(TEXT("invalid frame selects Off"),
		AcSurfaceResponsePrivate::SelectShaderTier(Ultra, false), static_cast<uint8>(0));
	TestEqual(TEXT("recovered frame restores Ultra"),
		AcSurfaceResponsePrivate::SelectShaderTier(Ultra, true), static_cast<uint8>(3));
	TestEqual(TEXT("active accumulation buffer remains authoritative"),
		AcSurfaceResponsePrivate::SelectSnowSettlementGate(true, 0.25f, 0.75f), 0.25f);
	TestEqual(TEXT("settlement gate stays at authored one-metre density"),
		AcSurfaceResponsePrivate::SnowSettlementTexelsPerBlock, 192);
	TestEqual(TEXT("durable history upload stays at its native tile density"),
		AcSurfaceResponsePrivate::SnowHistoryTexelsPerBlock, 32);
	int32 OldBlockX = -1;
	int32 OldBlockY = -1;
	TestTrue(TEXT("adjacent window overlap reuses the matching old tile"),
		AcSurfaceResponsePrivate::ResolveSnowGateReuseBlock(
			42, 33, 41, 32, 3, OldBlockX, OldBlockY));
	TestEqual(TEXT("overlap maps the old X tile"), OldBlockX, 1);
	TestEqual(TEXT("overlap maps the old Y tile"), OldBlockY, 1);
	TestFalse(TEXT("incoming strip is not mistaken for overlap"),
		AcSurfaceResponsePrivate::ResolveSnowGateReuseBlock(
			42, 31, 41, 32, 3, OldBlockX, OldBlockY));
	TestTrue(TEXT("cache retains the complete adjacent lookahead window"),
		AcSurfaceResponsePrivate::IsSnowGateCacheResident(42, 33, 40, 35));
	TestFalse(TEXT("cache evicts beyond adjacent lookahead"),
		AcSurfaceResponsePrivate::IsSnowGateCacheResident(42, 33, 39, 35));
	TestEqual(TEXT("south-edge prewarm selects the incoming row"),
		AcSurfaceResponsePrivate::SnowPrewarmStripBlock(42, 33, 2, 1),
		FIntPoint(43, 31));
	const FIntPoint EastMapEdge = AcSurfaceResponsePrivate::SnowPrewarmStripBlock(
		254, 33, 1, -1);
	TestEqual(TEXT("east-edge prewarm maps the incoming column before rejection"),
		EastMapEdge, FIntPoint(256, 32));
	TestFalse(TEXT("map-edge prewarm rejects the out-of-range landblock"),
		AcSurfaceResponsePrivate::IsSnowLandblockCoordinateValid(
			EastMapEdge.X, EastMapEdge.Y));
	// #7941: Winter's settled cover keeps the ground buffer awake for tracks in clear weather; Default still sleeps.
	TestFalse(TEXT("clear Default weather with no fresh snow sleeps"),
		AcSurfaceResponsePrivate::KeepsSnowBufferAwake(false, 0.0f, false));
	TestTrue(TEXT("Winter on the tracks tier stays awake in clear weather"),
		AcSurfaceResponsePrivate::KeepsSnowBufferAwake(false, 0.0f, true));
	TestTrue(TEXT("snowfall wakes it"), AcSurfaceResponsePrivate::KeepsSnowBufferAwake(true, 0.0f, false));
	TestTrue(TEXT("fresh depth keeps it awake"), AcSurfaceResponsePrivate::KeepsSnowBufferAwake(false, 0.01f, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSurfaceResponseSnowResizeTest,
	"Mattekar.Environment.SurfaceResponse.SnowBufferQualityResize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSurfaceResponseSnowResizeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UMaterialInterface* SnowMaterial = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Mattekar/RuntimeContent/M_AcSnowAccumulate.M_AcSnowAccumulate"));
	if (!TestNotNull(TEXT("snow accumulation material loads"), SnowMaterial))
	{
		return false;
	}
	UWorld::InitializationValues Initialization;
	Initialization.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false, NAME_None, nullptr,
		true, ERHIFeatureLevel::Num, &Initialization);
	if (!TestNotNull(TEXT("preview world creates"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	TStrongObjectPtr<UAcAssetLibrary> Assets(NewObject<UAcAssetLibrary>(World));
	Assets->SnowAccumulationMaterial = SnowMaterial;
	TStrongObjectPtr<UAcWorldStreamer> Streamer(NewObject<UAcWorldStreamer>(World));
	TStrongObjectPtr<UAcSurfaceResponseDomain> Domain(NewObject<UAcSurfaceResponseDomain>(World));
	Domain->Assets = Assets.Get();
	Domain->Streamer = Streamer.Get();

	// Initial standard-tier creation (High) and simulated completed startup scrub + live Winter snow.
	TestTrue(TEXT("High snow buffer initializes"), Domain->EnsureSnowResources(World, false));
	TestEqual(TEXT("High snow buffer uses standard resolution"), Domain->SnowBufferResolution, 576);
	TestFalse(TEXT("High snow buffer is not Ultra"), Domain->bSnowUltra);

	Domain->bSnowStartupScrubCompleted = true;
	Domain->SnowStartupScrubRemaining = 0.0f;
	Domain->bHaveSnowAnchor = true;
	Domain->SnowAnchorWord = 0xA9B4;
	Domain->SnowMinBlockX = 0xA8;
	Domain->SnowMinBlockY = 0xB3;
	Domain->SnowCoverDepth = 0.25f;
	Domain->SnowDepthUpperBound = 0.28f;
	Domain->bSnowSimulationAwake = true;

	// Seed the published High target with known nonzero depth (R) and compaction (G).
	constexpr float SeedDepth = 0.22f;
	constexpr float SeedCompaction = 0.40f;
	UKismetRenderingLibrary::ClearRenderTarget2D(
		World, Domain->SnowDepthA, FLinearColor(SeedDepth, SeedCompaction, 0.0f, 1.0f));
	FlushRenderingCommands();

	auto VerifyCenterSnowPixels = [this](const TCHAR* Label, UTextureRenderTarget2D* Target, int32 ExpectedSize)
	{
		FlushRenderingCommands();
		if (!TestTrue(Label, Target && Target->SizeX == ExpectedSize && Target->SizeY == ExpectedSize))
		{
			return;
		}
		// Without a renderer (the headless -nullrhi run) a render target has no resource and no pixels to read: the
		// resize and the state above are what that run can check (#8343).
		if (!FApp::CanEverRender())
		{
			return;
		}
		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		if (!TestNotNull(TEXT("snow target render resource is valid"), Resource))
		{
			return;
		}
		const int32 Center = ExpectedSize / 2;
		const FIntRect Patch(Center - 2, Center - 2, Center + 2, Center + 2);
		TArray<FLinearColor> Pixels;
		if (!TestTrue(TEXT("snow target pixels read back"),
				Resource->ReadLinearColorPixels(Pixels, FReadSurfaceDataFlags(), Patch)) ||
			!TestTrue(TEXT("snow target pixel patch is non-empty"), !Pixels.IsEmpty()))
		{
			return;
		}
		const FLinearColor& Sample = Pixels[Pixels.Num() / 2];
		TestTrue(FString::Printf(TEXT("%s preserves snow depth (got %.3f, expected %.3f)"),
				Label, Sample.R, SeedDepth),
			FMath::IsNearlyEqual(Sample.R, SeedDepth, 0.02f));
		TestTrue(FString::Printf(TEXT("%s preserves track compaction (got %.3f, expected %.3f)"),
				Label, Sample.G, SeedCompaction),
			FMath::IsNearlyEqual(Sample.G, SeedCompaction, 0.02f));
	};

	// Live High -> Ultra resize must preserve anchor, cover depth, GPU pixels, and skip the 2 s scrub hold (#8219).
	TestTrue(TEXT("High -> Ultra resize succeeds"), Domain->EnsureSnowResources(World, true));
	TestTrue(TEXT("Ultra flag updates on resize"), Domain->bSnowUltra);
	TestEqual(TEXT("Ultra resize switches to 2880x2880"), Domain->SnowBufferResolution, 2880);
	TestTrue(TEXT("Ultra target A matches new size"), Domain->SnowDepthA && Domain->SnowDepthA->SizeX == 2880);
	TestTrue(TEXT("Ultra target B matches new size"), Domain->SnowDepthB && Domain->SnowDepthB->SizeX == 2880);
	TestTrue(TEXT("High -> Ultra preserves live snow anchor"), Domain->bHaveSnowAnchor);
	TestEqual(TEXT("High -> Ultra preserves snow cover depth"), Domain->SnowCoverDepth, 0.25f);
	TestEqual(TEXT("High -> Ultra preserves snow depth upper bound"), Domain->SnowDepthUpperBound, 0.28f);
	TestEqual(TEXT("High -> Ultra does not re-arm startup scrub"), Domain->SnowStartupScrubRemaining, 0.0f);
	VerifyCenterSnowPixels(TEXT("High -> Ultra resized SnowDepthA"), Domain->SnowDepthA, 2880);

	// Live Ultra -> High resize must likewise preserve GPU snow pixels seamlessly.
	TestTrue(TEXT("Ultra -> High resize succeeds"), Domain->EnsureSnowResources(World, false));
	TestFalse(TEXT("High flag updates on resize"), Domain->bSnowUltra);
	TestEqual(TEXT("High resize switches back to 576x576"), Domain->SnowBufferResolution, 576);
	TestTrue(TEXT("Ultra -> High preserves live snow anchor"), Domain->bHaveSnowAnchor);
	TestEqual(TEXT("Ultra -> High preserves snow cover depth"), Domain->SnowCoverDepth, 0.25f);
	TestEqual(TEXT("Ultra -> High does not re-arm startup scrub"), Domain->SnowStartupScrubRemaining, 0.0f);
	VerifyCenterSnowPixels(TEXT("Ultra -> High resized SnowDepthA"), Domain->SnowDepthA, 576);

	// Dropping the ground buffer (e.g. Low quality) and returning to Ultra must not re-arm editor scrub.
	Domain->ReleaseSurfaceResources();
	TestTrue(TEXT("recreating snow buffer after Low succeeds"), Domain->EnsureSnowResources(World, true));
	TestEqual(TEXT("recreated buffer skips one-time editor startup scrub"), Domain->SnowStartupScrubRemaining, 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSurfaceResponseDrawnSnowDepthTest,
	"Mattekar.Environment.SurfaceResponse.DrawnSnowDepth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSurfaceResponseDrawnSnowDepthTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	constexpr uint32 ShoushiBlock = 0xD954;
	constexpr uint32 HoltburgBlock = 0xA9B4;
	constexpr int32 TileSize = AcSurfaceResponsePrivate::SnowHistoryTexelsPerBlock;
	const FVector Local(152.27, 91.31, 20.0);

	// Pure policy boundary checks (#8454).
	TestEqual(TEXT("dormant buffer reports no drawn terrain snow"),
		AcSurfaceResponsePrivate::ResolveDrawnTerrainSnowDepth(true, true, false, true, 0.30f, 0.0f, 0.30f), 0.0f);
	TestEqual(TEXT("zero upper bound reports no drawn terrain snow"),
		AcSurfaceResponsePrivate::ResolveDrawnTerrainSnowDepth(true, true, true, true, 0.0f, 0.0f, 0.30f), 0.0f);
	TestEqual(TEXT("out-of-window block reports no drawn terrain snow"),
		AcSurfaceResponsePrivate::ResolveDrawnTerrainSnowDepth(true, true, true, false, 0.30f, 0.0f, 0.30f), 0.0f);
	TestEqual(TEXT("missing ground buffer on High/Ultra reports no drawn terrain snow"),
		AcSurfaceResponsePrivate::ResolveDrawnTerrainSnowDepth(true, false, true, true, 0.30f, 0.25f, 0.30f), 0.0f);
	TestEqual(TEXT("active in-window tile clamps to upper bound"),
		AcSurfaceResponsePrivate::ResolveDrawnTerrainSnowDepth(true, true, true, true, 0.20f, 0.0f, 0.30f), 0.20f);
	TestEqual(TEXT("Low tier follows direct snow cover depth"),
		AcSurfaceResponsePrivate::ResolveDrawnTerrainSnowDepth(false, false, false, false, 0.20f, 0.12f, 0.30f), 0.12f);

	// Domain state regression: stale Winter tile at Shoushi must not produce snow depth or snow
	// footstep puffs once the ground buffer is dormant, unanchored, or anchored elsewhere.
	TStrongObjectPtr<UAcSurfaceResponseDomain> Domain(NewObject<UAcSurfaceResponseDomain>());
	Domain->TerrainSnowDepthHistory.Init(0.0f, 65536);
	Domain->TerrainSnowDepthHistory[ShoushiBlock] = 0.30f;
	UAcSurfaceResponseDomain::FAcTerrainSnowTile StaleTile;
	StaleTile.Depth.Init(255, TileSize * TileSize);
	Domain->TerrainSnowTiles.Add(ShoushiBlock, MoveTemp(StaleTile));
	Domain->SnowDepthA = NewObject<UTextureRenderTarget2D>(Domain.Get());
	Domain->bSnowGroundBufferTier = true;

	// 1. Dormant / post-ResetSnow (e.g. returned to Shoushi in Autumn after Winter snowfall).
	Domain->bSnowSimulationAwake = false;
	Domain->bHaveSnowAnchor = false;
	Domain->SnowDepthUpperBound = 0.0f;
	const float DormantDepth = Domain->SampleDrawnTerrainSnowDepth(ShoushiBlock, Local);
	TestEqual(TEXT("dormant Shoushi returns zero drawn snow despite stale 0.30 m Winter tile"),
		DormantDepth, 0.0f);

	FAcEnvironmentPresentationState Environment;
	Environment.EnvironmentStateGeneration = 5;
	Environment.bValid = true;
	Environment.bWeatherValid = true;
	Environment.bSpatialServicesValid = true;
	FAcEnvironmentSpatialSampleV1 Spatial;
	Spatial.EnvironmentStateGeneration = Environment.EnvironmentStateGeneration;
	Spatial.SkyExposure = 1.0f;
	Spatial.TerrainHeightAbsoluteCm = 2000.0f;
	Spatial.bTerrainHeightValid = true;
	Spatial.bValid = true;
	Spatial.VisibleSnowCover = 0.0f;
	Spatial.TerrainSnowDepthM = DormantDepth;
	TestEqual(TEXT("Autumn grass footsteps classify as Grass, not Snow"),
		UAcEffectsDomain::ClassifyEnvironmentalContactForTesting(
			Environment, Spatial, EAcTerrainFootingV1::Grass, 2005.0f).Class,
		EAcEnvironmentalContactParticleClassV1::Grass);

	// 2. Awake on another 3x3 window (Holtburg) must not leak Shoushi's stale tile.
	Domain->bSnowSimulationAwake = true;
	Domain->bHaveSnowAnchor = true;
	Domain->SnowMinBlockX = static_cast<int32>((HoltburgBlock >> 8) & 0xff) - 1;
	Domain->SnowMinBlockY = static_cast<int32>(HoltburgBlock & 0xff) - 1;
	Domain->SnowDepthUpperBound = 0.25f;
	TestEqual(TEXT("out-of-window Shoushi returns zero drawn snow"),
		Domain->SampleDrawnTerrainSnowDepth(ShoushiBlock, Local), 0.0f);

	// 3. Clear Winter on Ultra (tracks awake, fresh upper bound zero): drawn fresh depth is zero,
	// while Winter's visible cover still produces Snow puffs.
	Domain->SnowMinBlockX = static_cast<int32>((ShoushiBlock >> 8) & 0xff) - 1;
	Domain->SnowMinBlockY = static_cast<int32>(ShoushiBlock & 0xff) - 1;
	Domain->SnowDepthUpperBound = 0.0f;
	TestEqual(TEXT("tracks-only awake buffer with zero fresh bound returns zero depth"),
		Domain->SampleDrawnTerrainSnowDepth(ShoushiBlock, Local), 0.0f);
	Spatial.TerrainSnowDepthM = 0.0f;
	Spatial.VisibleSnowCover = 0.85f;
	TestEqual(TEXT("Winter settled cover still produces Snow footstep puffs"),
		UAcEffectsDomain::ClassifyEnvironmentalContactForTesting(
			Environment, Spatial, EAcTerrainFootingV1::Grass, 2005.0f).Class,
		EAcEnvironmentalContactParticleClassV1::Snow);

	// 4. Active snowfall/melt inside the anchored window reports drawn depth clamped to upper bound.
	Domain->SnowDepthUpperBound = 0.20f;
	const float ActiveDepth = Domain->SampleDrawnTerrainSnowDepth(ShoushiBlock, Local);
	TestEqual(TEXT("active in-window snow depth clamps to upper bound"), ActiveDepth, 0.20f);
	Spatial.VisibleSnowCover = 0.0f;
	Spatial.TerrainSnowDepthM = ActiveDepth;
	TestEqual(TEXT("drawn fresh snow depth still produces Snow puffs"),
		UAcEffectsDomain::ClassifyEnvironmentalContactForTesting(
			Environment, Spatial, EAcTerrainFootingV1::Grass, 2005.0f).Class,
		EAcEnvironmentalContactParticleClassV1::Snow);

	// 5. Low tier ignores stale ground-buffer tiles and tracks scalar SnowCoverDepth.
	Domain->bSnowGroundBufferTier = false;
	Domain->SnowDepthA = nullptr;
	Domain->SnowCoverDepth = 0.0f;
	TestEqual(TEXT("Low tier with zero scalar cover returns zero despite stale tile"),
		Domain->SampleDrawnTerrainSnowDepth(ShoushiBlock, Local), 0.0f);
	Domain->SnowCoverDepth = 0.12f;
	TestEqual(TEXT("Low tier with active scalar cover returns SnowCoverDepth"),
		Domain->SampleDrawnTerrainSnowDepth(ShoushiBlock, Local), 0.12f);

	return true;
}

#endif
