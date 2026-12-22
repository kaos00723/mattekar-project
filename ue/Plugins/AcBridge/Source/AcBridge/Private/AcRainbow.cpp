#include "AcRainbow.h"

#include "AcBridgeLog.h"
#include "AcWorldTeardownHelpers.h"
#include "Util/AcWeatherMath.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

static TAutoConsoleVariable<int32> CVarRainbow(TEXT("ac.weather.Rainbow"), 1,
	TEXT("1 = enable physically oriented rainbows during sun-breaks and passing showers (#9068); 0 = off."));
static TAutoConsoleVariable<float> CVarForceRainbow(TEXT("ac.weather.ForceRainbow"), -1.0f,
	TEXT("Developer override: -1 = automatic weather/sun-break gating, 0..1 = force rainbow strength while sun is below 42 deg."));
static TAutoConsoleVariable<float> CVarRainbowOpacity(TEXT("ac.weather.RainbowOpacity"), 1.0f,
	TEXT("Developer opacity multiplier (0..3) for rainbows."));

static const TCHAR* const RainbowMaterialPath = TEXT("/Game/Mattekar/Rendition/Sky/M_AcRainbow.M_AcRainbow");

void UAcRainbow::BuildRainbowDome(double RadiusCm,
	TArray<FVector>& OutVerts,
	TArray<int32>& OutTris,
	TArray<FVector>& OutNormals,
	TArray<FVector2D>& OutUVs)
{
	OutVerts.Reset();
	OutTris.Reset();
	OutNormals.Reset();
	OutUVs.Reset();

	constexpr int32 RadialBands = 14;
	constexpr int32 AzimuthSegments = 72;
	constexpr int32 RadialRings = RadialBands + 1;
	constexpr int32 AzimuthCols = AzimuthSegments + 1;

	const double SafeRadius = FMath::Max(RadiusCm, 10000.0);
	const double MinThetaRad = FMath::DegreesToRadians(static_cast<double>(MinConeAngleDeg));
	const double MaxThetaRad = FMath::DegreesToRadians(static_cast<double>(MaxConeAngleDeg));

	OutVerts.Reserve(RadialRings * AzimuthCols);
	OutNormals.Reserve(RadialRings * AzimuthCols);
	OutUVs.Reserve(RadialRings * AzimuthCols);
	OutTris.Reserve(RadialBands * AzimuthSegments * 6);

	for (int32 Ring = 0; Ring < RadialRings; ++Ring)
	{
		const double V = static_cast<double>(Ring) / static_cast<double>(RadialBands);
		const double Theta = FMath::Lerp(MinThetaRad, MaxThetaRad, V);
		const double CosTheta = FMath::Cos(Theta);
		const double SinTheta = FMath::Sin(Theta);

		for (int32 Col = 0; Col < AzimuthCols; ++Col)
		{
			const double U = static_cast<double>(Col) / static_cast<double>(AzimuthSegments);
			const double Phi = U * UE_TWO_PI;
			const double CosPhi = FMath::Cos(Phi);
			const double SinPhi = FMath::Sin(Phi);

			const FVector Dir(CosTheta, SinTheta * CosPhi, SinTheta * SinPhi);
			OutVerts.Add(Dir * SafeRadius);
			OutNormals.Add(-Dir);
			OutUVs.Add(FVector2D(static_cast<float>(U), static_cast<float>(V)));
		}
	}

	// Wind triangles clockwise as seen from the origin inside the dome (in UE's left-handed frame,
	// Cross(B - A, C - A) points outward along +Dir so front faces point inward toward the camera).
	for (int32 Ring = 0; Ring < RadialBands; ++Ring)
	{
		for (int32 Col = 0; Col < AzimuthSegments; ++Col)
		{
			const int32 I00 = Ring * AzimuthCols + Col;
			const int32 I10 = I00 + 1;
			const int32 I01 = (Ring + 1) * AzimuthCols + Col;
			const int32 I11 = I01 + 1;

			OutTris.Add(I00);
			OutTris.Add(I01);
			OutTris.Add(I11);

			OutTris.Add(I00);
			OutTris.Add(I11);
			OutTris.Add(I10);
		}
	}
}

bool UAcRainbow::EnsureRig(UWorld& World)
{
	if (Rig && Rig->GetWorld() == &World && Shell && DynamicMaterial)
	{
		return true;
	}
	if (bRigFailed)
	{
		return false;
	}
	Reset();
	ParentMaterial = LoadObject<UMaterialInterface>(nullptr, RainbowMaterialPath);
	if (!ParentMaterial)
	{
		bRigFailed = true;
		UE_LOG(LogAcWeather, Warning, TEXT("AC rainbow: %s missing -- run AcStarSkyAssetGen -RainbowOnly"), RainbowMaterialPath);
		return false;
	}
	DynamicMaterial = UMaterialInstanceDynamic::Create(ParentMaterial, this);
	if (!DynamicMaterial)
	{
		bRigFailed = true;
		return false;
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	Rig = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (!Rig)
	{
		bRigFailed = true;
		return false;
	}
	USceneComponent* Root = NewObject<USceneComponent>(Rig, TEXT("RainbowRoot"));
	Root->SetMobility(EComponentMobility::Movable);
	Root->RegisterComponent();
	Rig->SetRootComponent(Root);

	Shell = NewObject<UProceduralMeshComponent>(Rig, TEXT("RainbowDome"));
	Shell->SetMobility(EComponentMobility::Movable);
	Shell->SetCastShadow(false);
	Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shell->SetCanEverAffectNavigation(false);
	Shell->bReceivesDecals = false;
	Shell->bAffectDynamicIndirectLighting = false;
	Shell->bAffectDistanceFieldLighting = false;
	Shell->bVisibleInRayTracing = false;
	Shell->bUseAsyncCooking = false;
	// Draw just behind near rain sprites and right alongside distant rain curtains in MTP_AfterMotionBlur.
	Shell->SetTranslucentSortPriority(-45);
	Shell->SetBoundsScale(2.0f);
	Shell->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
	Shell->RegisterComponent();

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	BuildRainbowDome(DomeRadiusCm, Verts, Tris, Normals, UVs);
	Shell->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	Shell->SetMaterial(0, DynamicMaterial);
	Shell->SetVisibility(false);
	bMeshCreated = true;
	bVisible = false;
	return true;
}

void UAcRainbow::Update(UWorld& World, const FAcRainbowParams& Params)
{
	const float OpacityScale = FMath::Clamp(CVarRainbowOpacity.GetValueOnGameThread(), 0.0f, 3.0f);
	const float Forced = CVarForceRainbow.GetValueOnGameThread();
	if (!Params.bVisible || CVarRainbow.GetValueOnGameThread() == 0 || OpacityScale <= 0.001f)
	{
		Hide();
		return;
	}

	const FVector SunDir = Params.SunDirection.GetSafeNormal();
	if (SunDir.IsNearlyZero())
	{
		Hide();
		return;
	}

	const float Strength = AcWeatherMath::RainbowBaseStrength(
		static_cast<float>(SunDir.Z),
		Params.NightBlend,
		Params.RainIntensity,
		Params.RecentRainTail,
		Params.bStormCapable,
		Forced);
	if (Strength <= 0.005f)
	{
		Hide();
		return;
	}

	APlayerController* Controller = World.GetFirstPlayerController();
	if (!Controller || !EnsureRig(World))
	{
		Hide();
		return;
	}

	FVector ViewLocation = FVector::ZeroVector;
	FRotator ViewRotation = FRotator::ZeroRotator;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	// Aim local +X strictly along the antisolar axis (-SunDir) centered on the viewer.
	const FVector AntisolarDir = -SunDir;
	Rig->SetActorLocationAndRotation(ViewLocation, AntisolarDir.Rotation());

	const float SecondaryWeight = AcWeatherMath::RainbowSecondaryWeight(Strength);
	const float ForceBlend = Forced >= 0.0f ? 1.0f : 0.0f;
	const float CloudBottomCm = FMath::Clamp(Params.LayerBottomKm * 100000.0f, 120000.0f, 500000.0f);

	DynamicMaterial->SetVectorParameterValue(TEXT("SunDirection"),
		FLinearColor(static_cast<float>(SunDir.X), static_cast<float>(SunDir.Y), static_cast<float>(SunDir.Z), 0.0f));
	DynamicMaterial->SetVectorParameterValue(TEXT("SunColor"),
		FLinearColor(Params.SunColor.R, Params.SunColor.G, Params.SunColor.B, 1.0f));
	DynamicMaterial->SetVectorParameterValue(TEXT("CloudTravel"),
		FLinearColor(static_cast<float>(Params.MacroTravelUV.X), static_cast<float>(Params.MacroTravelUV.Y), Params.MacroScaleCm, 0.0f));
	DynamicMaterial->SetVectorParameterValue(TEXT("WindDirection"),
		FLinearColor(static_cast<float>(Params.WindDir.X), static_cast<float>(Params.WindDir.Y), Params.DetailPhase, 0.0f));
	DynamicMaterial->SetVectorParameterValue(TEXT("CloudParams"),
		FLinearColor(Params.Coverage, Params.CloudType, CloudBottomCm, Params.RainIntensity));
	DynamicMaterial->SetVectorParameterValue(TEXT("RainbowParams"),
		FLinearColor(Strength, SecondaryWeight, OpacityScale, ForceBlend));

	if (!bVisible)
	{
		Shell->SetVisibility(true);
		bVisible = true;
	}
}

void UAcRainbow::Hide()
{
	if (Shell && bVisible)
	{
		Shell->SetVisibility(false);
		bVisible = false;
	}
}

void UAcRainbow::Reset()
{
	if (Rig)
	{
		AcWorldTeardown::DestroyActorUnlessTearingDown(Rig);
	}
	Rig = nullptr;
	Shell = nullptr;
	ParentMaterial = nullptr;
	DynamicMaterial = nullptr;
	bMeshCreated = false;
	bVisible = false;
	bRigFailed = false;
}
