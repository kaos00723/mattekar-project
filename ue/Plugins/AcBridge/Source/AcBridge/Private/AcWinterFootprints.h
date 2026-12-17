#pragma once

#include "AcBiomeRestingPress.h"
#include "AcEnvironmentInteractionDomain.h"
#include "UObject/Object.h"
#include "AcWinterFootprints.generated.h"

class UAcWaterDomain;
class UAcWorldStreamer;
class UDecalComponent;
class UTexture2D;
class UMaterialInstanceDynamic;

// Independent of the animation rate. Sweep continuity belongs to the contact producer.
struct FAcWinterStride
{
	float DistanceCm = 0.0f;
	bool bRight = false;

	void Advance(const FVector& Start, const FVector& End, float SpeedCmPerSecond,
		TFunctionRef<void(const FVector&, const FVector2D&, bool)> Emit);
};

/** One ground projection and one bounded grid shared by all nearby movers. */
UCLASS(Transient)
class UAcWinterFootprints final : public UObject
{
	GENERATED_BODY()

public:
	void Update(UWorld& World, UAcWorldStreamer& Streamer, const FAcEnvironmentContactFrame& Contacts,
		const FVector& Player, double Seconds, float Winter, bool bPlayerInEnvCell = false,
		const UAcWaterDomain* Water = nullptr);
	void Clear();
	void AddGrassPresses(TArray<FAcBiomeRestingPressV1::FStamp>& Presses) const;
	/** Trace the drawn terrain surface under a sole, falling back to the bilinear heightfield only when collision is absent. */
	static bool ResolvePrintGround(const UWorld& World, const FVector& SoleAbsoluteCm,
		TFunctionRef<bool(float&)> BilinearFallbackFn, float& OutGroundZ);
	/** Whether print ground stands clear of the terrain waterline. A flooded cell's terrain sits at the water surface
	 *  (the client sinks a wader below it), so a print there would draw on the water (#8652). */
	static bool IsAboveWaterline(float GroundZ, TFunctionRef<bool(float&)> WaterSurfaceFn);

private:
	friend class FAcWinterPressBudgetTest;

	struct FPrint
	{
		FVector Center = FVector::ZeroVector;
		FVector2D Forward = FVector2D::ZeroVector;
		double StartSeconds = -100.0;
		float Cover = 0.0f;
		bool bRight = false;
	};

	// Reserved ring slices prevent a crowd from evicting the player's trail.
	static constexpr int32 LocalCount = 96;
	static constexpr int32 PlayerCount = 64;
	static constexpr int32 CreatureCount = 16;
	static constexpr int32 Capacity = LocalCount + PlayerCount + CreatureCount;
	FPrint Prints[Capacity];
	int32 NextLocal = 0;
	int32 NextPlayer = 0;
	int32 NextCreature = 0;
	TMap<uint32, FAcWinterStride> Strides;
	double LastUploadSeconds = -1.0;
	FPresentationSourceEpochV1 Epoch;
	uint64 Generation = 0;
	TArray<FAcBiomeRestingPressV1::FStamp> Grass;

	UPROPERTY(Transient)
	TObjectPtr<UDecalComponent> Projection = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> Grid = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Material = nullptr;

	bool EnsureProjection(UWorld& World);
	void Upload(UWorld& World, const FVector& Player, double Seconds, float Winter);
};
