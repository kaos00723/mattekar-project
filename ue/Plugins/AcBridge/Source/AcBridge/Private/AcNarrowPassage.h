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
	FOpening Ends[3];
	FEndWall EndWall;
	int32 Count = 2;
	bool bOchre = false;
	bool bGrade = false;
};

/** One to three full-height openings, with a continuous floor, roof and banks. */
bool Measure(const FAcEnvCell& Cell, FRun& OutRun);
TArray<FProcMeshSection> Build(const FRun& Run, uint32 Variant);
FTransform QuartzMount(const FRun& Run);
}
