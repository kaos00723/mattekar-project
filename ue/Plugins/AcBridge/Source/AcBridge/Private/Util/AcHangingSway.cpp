#include "Util/AcHangingSway.h"

#include "AcLightingController.h"
#include "AcTownDecorationAssets.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Util/AcWindWake.h"

static const TCHAR* AcHangingWeatherCollectionPath = TEXT("/Game/Mattekar/RuntimeContent/MPC_AcWeather.MPC_AcWeather");
// Close enough that a swing of a few centimetres can be seen.
static constexpr double AcHangingSwayReachCm = 6000.0;
// How far a full-strength spell wake passing beneath kicks it, radians (about 3 degrees), and the most it swings so
// (about 6) (#4951): a pendulum at its chain's length, ringing down after.
static constexpr float AcHangingWakeRadians = 0.06f;
static constexpr float AcHangingWakeMaxRadians = 0.1f;

bool AcHangingSway::IsInReach(UWorld& World, const FVector& Location)
{
	const APlayerController* Controller = World.GetFirstPlayerController();
	const APlayerCameraManager* Camera = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	return Camera && UAcLightingController::IsPlayerInDungeon() &&
		FVector::DistSquared(Camera->GetCameraLocation(), Location) <= FMath::Square(AcHangingSwayReachCm);
}

FTransform AcHangingSway::Pose(UWorld& World, TObjectPtr<UMaterialParameterCollection>& InOutCollection,
	const FTransform& KitToWorld, const FVector& Pivot, const FVector& Body)
{
	if (!InOutCollection) { InOutCollection = AcTownDecorationAssets::Resolve<UMaterialParameterCollection>(AcHangingWeatherCollectionPath); }
	AcHangingSway::FWind Wind;
	AcWindWake::FState Wakes;
	if (const UMaterialParameterCollectionInstance* Weather =
		InOutCollection ? World.GetParameterCollectionInstance(InOutCollection) : nullptr)
	{
		FLinearColor Value = FLinearColor::Transparent;
		if (Weather->GetVectorParameterValue(TEXT("BiomeWind"), Value)) { Wind.Wind = FVector2D(Value.R, Value.G); }
		if (Weather->GetVectorParameterValue(TEXT("WindPhaseOffset"), Value)) { Wind.PhaseOffset = FVector2D(Value.R, Value.G); }
		Weather->GetScalarParameterValue(TEXT("BiomeReducedMotion"), Wind.Reduced);
		AcWindWake::Read(*Weather, Wakes);
	}
	const float LengthCm = static_cast<float>(Pivot.Z - Body.Z);
	// The gust field is laid out in absolute world XY, so a rebase does not move it.
	const FVector Absolute = KitToWorld.TransformPosition(Pivot) + FVector(World.OriginLocation);
	const FVector2D AbsoluteXY(Absolute.X, Absolute.Y);
	const AcHangingSway::FSwing Swing = AcHangingSway::Swing(Wind, AbsoluteXY,
		LengthCm, static_cast<float>(World.GetTimeSeconds()));
	FQuat Tilt = FQuat::Identity;
	const FVector Downwind = KitToWorld.InverseTransformVectorNoScale(FVector(Swing.Direction.X, Swing.Direction.Y, 0.0))
		.GetSafeNormal2D();
	if (!Downwind.IsZero())
	{
		// Turning about Cross(-Z, D) by a positive angle carries the bottom toward D.
		const FVector LeftOf(-Downwind.Y, Downwind.X, 0.0);
		Tilt = FQuat(FVector::CrossProduct(FVector::DownVector, Downwind), Swing.Along) *
			FQuat(FVector::CrossProduct(FVector::DownVector, LeftOf), Swing.Across);
	}
	// A spell flying past beneath kicks the body (#4951), which swings back and rings down at its pendulum's rate.
	const FVector2D Kick = AcWindWake::Push(Wakes, KitToWorld.TransformPosition(Body),
		AcWindSqrt(980.0f / LengthCm) / 6.2831853f) * AcHangingWakeRadians * (1.0f - AcWindClamp(Wind.Reduced));
	if (!Kick.IsNearlyZero())
	{
		const FVector Toward = KitToWorld.InverseTransformVectorNoScale(FVector(Kick.X, Kick.Y, 0.0)).GetSafeNormal2D();
		const float Angle = FMath::Min(static_cast<float>(Kick.Size()), AcHangingWakeMaxRadians);
		if (!Toward.IsZero())
		{
			Tilt = FQuat(FVector::CrossProduct(FVector::DownVector, Toward), Angle) * Tilt;
		}
	}
	return FTransform(Tilt, Pivot - Tilt.RotateVector(Pivot));
}
