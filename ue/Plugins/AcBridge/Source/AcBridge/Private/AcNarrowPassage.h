#pragma once

#include "Containers/Array.h"
#include "Math/Transform.h"

struct FAcEnvCell;
struct FProcMeshSection;

namespace AcNarrowPassage
{
/** Endpoints in the shell's render frame, cm. Half spans follow a bank on a run and wind around a fork. */
struct FOpening
{
	FVector Center = FVector::ZeroVector;
	FVector HalfSpan = FVector::ZeroVector;
	bool bJoined = false;
};

/** Blind passage measurements from the floor and the half profile at the mouth, cm. */
struct FEndWall
{
	FVector2D Bank[4] = {FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector};
	double Depth = 0.;
	double Recess = 0.;
	double Rise = 0.;
};

struct FRun
{
	FOpening Ends[4];
	/** For a square hub the mouths can extend different distances past its edges. */
	FVector Hub = FVector::ZeroVector;
	bool bHub = false;
	/** A sweep would bridge the inside of a bend or collapse at a fork tip. */
	bool bFan = false;
	TArray<FVector> Banks[2];
	FEndWall EndWall;
	int32 Count = 2;
	bool bOchre = false;
	bool bGrade = false;
};

/** Full-height openings, with a continuous floor, roof and banks. */
bool Measure(const FAcEnvCell& Cell, FRun& OutRun);
/** Use the same boundary subdivisions and arch on both sides of a chamber join. */
void AppendChamberRim(const FTransform& Chart, TArray<FVector>& OutPoints, bool bIncludeFloor = false);
/** Displacement of a rectangular doorway onto the shared narrow passage ring. */
FVector JoinedOffset(const FVector& Point);
FVector ChamberOffset(const FVector& Point);
TArray<FProcMeshSection> Build(const FRun& Run, uint32 Variant, TConstArrayView<FTransform> ChamberEnds = {});
FTransform QuartzMount(const FRun& Run);
}
