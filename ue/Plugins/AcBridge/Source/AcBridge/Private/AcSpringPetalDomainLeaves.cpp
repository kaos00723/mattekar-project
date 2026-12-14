#include "AcSpringPetalDomain.h"

#include "AcAssetLibrary.h"
#include "AcAutumnCrown.ush"
#include "AcSeasonAssets.h"
#include "AcSeasonDomain.h"
#include "AcWorldStreamer.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Math/RandomStream.h"
#include "Util/AcFrameMath.h"
#include "Util/AcMeshCollision.h"

TArray<AcSpringPetals::FShoot> UAcSpringPetalDomain::ReadLeafShoots(const UStaticMesh& Mesh)
{
	// The wind importer's clearance can be bigger than the little tree itself.
	// Work in the unpadded local bounds before applying the instance scale and rotation.
	FBox Bounds = Mesh.GetBoundingBox();
	Bounds.Min += Mesh.GetNegativeBoundsExtension();
	Bounds.Max -= Mesh.GetPositiveBoundsExtension();
	TArray<AcSpringPetals::FShoot> Shoots;
	if (!Bounds.IsValid || Bounds.GetSize().GetMin() <= 0.0)
	{
		return Shoots;
	}
	// Stagger points around the lower half of the rounded crown. Leave foliage
	// between the release and the silhouette even on the downwind side.
	const FVector Centre = Bounds.GetCenter();
	const FVector Extent = Bounds.GetExtent();
	FRandomStream Random(static_cast<int32>(GetTypeHash(Mesh.GetPathName())));
	constexpr int32 Count = 20;
	Shoots.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Phase = (Index + Random.FRand()) / Count;
		const float Angle = Phase * UE_TWO_PI;
		const float Radius = Random.FRandRange(0.48f, 0.68f);
		const FVector Offset(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), Random.FRandRange(0.10f, 0.36f));
		Shoots.Add({Centre + Offset * Extent, Phase});
	}
	return Shoots;
}

void UAcSpringPetalDomain::GatherLeafHosts(const UWorld& World, const FVector& Camera)
{
	// Cache only the nearby tree handles. Check their visibility, instance
	// transforms and range each tick, so a hidden crown takes its leaves with it.
	const FVector Absolute = Camera + FVector(World.OriginLocation);
	if (World.GetTimeSeconds() < NextLeafSearch && FVector::DistSquared(Absolute, LastSearch) < FMath::Square(300.0))
	{
		return;
	}
	LeafHosts.Reset();
	NextLeafSearch = World.GetTimeSeconds() + 0.35;
	LastSearch = Absolute;
	// The ground leaf material fades away at 32 m. Allow for wind and camera motion.
	constexpr double Range = 3500.0;
	const FBox Search = FBox::BuildAABB(Camera, FVector(Range));
	constexpr double Block = AcUtil::AcLandblockMeters * AcUtil::AcToUe;
	constexpr int32 Last = AcUtil::AcExteriorLandblockCount - 1;
	const int32 EndX = FMath::Min(Last, FMath::FloorToInt32((Absolute.X + Range) / Block));
	const int32 EndY = FMath::Min(Last, FMath::FloorToInt32((-Absolute.Y + Range) / Block));
	for (int32 X = FMath::Max(0, FMath::FloorToInt32((Absolute.X - Range) / Block)); X <= EndX; ++X)
	{
		for (int32 Y = FMath::Max(0, FMath::FloorToInt32((-Absolute.Y - Range) / Block)); Y <= EndY; ++Y)
		{
			const uint32 Word = (X << 8) | Y;
			if (!Streamer->UsesDatOutdoors(Word))
			{
				Streamer->VisitAutumnCrowns(Word, Search,
					[this, &Search](UStaticMeshComponent& Tree, const FTransform& Transform, int32 Instance)
					{
						if (Search.IsInside(Transform.GetLocation()))
						{
							LeafHosts.Add(FLeafHost{&Tree, Instance});
						}
					});
			}
		}
	}
}

bool UAcSpringPetalDomain::CreateLeafRig(UWorld& World)
{
	// Wait for the ordinary drifts' asynchronous request on a season change.
	UMaterialInterface* Leaves = Cast<UMaterialInterface>(FSoftObjectPath(AcSeasonAssets::AutumnLeaves).ResolveObject());
	if (!Leaves)
	{
		return false;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Rig = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Rig)
	{
		return false;
	}
	Weather = Cast<UMaterialParameterCollection>(FSoftObjectPath(AcSeasonAssets::WeatherCollection).ResolveObject());
	LeafMesh = NewObject<UProceduralMeshComponent>(Rig, TEXT("AutumnLeafFall"), RF_Transient);
	Rig->SetRootComponent(LeafMesh);
	LeafMesh->SetMobility(EComponentMobility::Movable);
	LeafMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LeafMesh->SetGenerateOverlapEvents(false);
	LeafMesh->SetCanEverAffectNavigation(false);
	LeafMesh->SetCastShadow(false);
	LeafMesh->SetAffectDynamicIndirectLighting(false);
	LeafMesh->SetVisibleInRayTracing(false);
	AcUtil::OptOutOfCameraCollision(*LeafMesh);
	LeafMesh->SetMaterial(0, Leaves);
	LeafMesh->RegisterComponent();
	LeafTier.Invalidate();
	CachedOrigin = World.OriginLocation;
	return true;
}

void UAcSpringPetalDomain::DrawLeaves()
{
	using namespace AcSpringPetals;
	const TConstArrayView<FPetal> Leaves = Simulation.GetPetals();
	if (Leaves.IsEmpty())
	{
		LeafMesh->SetVisibility(false);
		return;
	}
	if (UAcAssetLibrary* Assets = LeafTier.BeginRefresh(*LeafMesh))
	{
		UMaterialInterface* Source = Cast<UMaterialInterface>(FSoftObjectPath(AcSeasonAssets::AutumnLeaves).ResolveObject());
		LeafMesh->SetMaterial(0, Assets->ResolveSurfaceShaderMaterial(Source));
	}

	// One fixed section. Collapse unused cards to the first leaf instead of
	// rebuilding topology as each leaf lands. UV1 selects the cutout used in the litter.
	constexpr int32 Capacity = MaxFallingLeaves + MaxRestingLeaves;
	const FVector Origin = LeafMesh->GetComponentLocation();
	LeafPositions.Init(Leaves[0].Location - Origin, Capacity * 6);
	LeafNormals.Init(FVector::UpVector, Capacity * 6);
	LeafColors.SetNumZeroed(Capacity * 6);
	LeafTangents.SetNum(Capacity * 6);
	int32 Vertex = 0;
	for (const FPetal& Leaf : Leaves)
	{
		const float Flutter = FMath::Sin(Leaf.Phase + Leaf.SpinRadians * 2.3f);
		const FQuat Heading(FVector::UpVector, Leaf.SwingHeading + 0.32f * FMath::Sin(Leaf.SpinRadians));
		const FQuat Rotation = Leaf.bResting ? Heading : Heading *
			FQuat(FVector::RightVector, -0.94f * Leaf.Swing(Leaf.Age)) *
			FQuat(FVector::ForwardVector, 0.55f * Flutter + 0.28f * FMath::Sin(Leaf.Phase));
		const FVector Across = Rotation.GetAxisX();
		const FVector Along = Rotation.GetAxisY();
		const FVector Up = Rotation.GetAxisZ();
		// Each release eases away separately when leaving Autumn, before the
		// common material masks the whole batch at the bottom of the fade.
		const float FadeEnd = 0.32f + 0.14f * FMath::Sin(Leaf.Phase);
		const float Size = FSimulation::Visibility(Leaf) * FMath::SmoothStep(0.05f, FadeEnd, Season->GetAutumnWeight());
		const float Length = (16.0f + 2.8f * FMath::Cos(Leaf.Phase)) * Size;
		const float Width = Length * 0.65f;
		const float Curl = Width * (Leaf.bResting ? 0.08f : 0.18f);
		const bool bGold = AcAutumnIsGold(Leaf.LeafTurn.GetValue());
		const FLinearColor Color = bGold ? FLinearColor(0.82f, 0.39f, 0.034f) : FLinearColor(0.59f, 0.13f, 0.024f);
		const FColor Pigment = (Color * (0.77f + 0.21f * FMath::Sin(Leaf.Phase))).ToFColor(false);
		for (int32 Row = 0; Row < 2; ++Row)
		{
			for (int32 Column = -1; Column <= 1; ++Column)
			{
				LeafPositions[Vertex] = Leaf.Location - Origin + Along * ((Row - 0.5f) * Length) +
					Across * (Column * 0.5f * Width) + Up * (Column ? Curl : 0.0f);
				LeafNormals[Vertex] = (Up - Across * (Column * 0.28f)).GetSafeNormal();
				LeafTangents[Vertex] = FProcMeshTangent(Across, false);
				LeafColors[Vertex++] = Pigment;
			}
		}
	}
	if (LeafMesh->GetNumSections() == 0)
	{
		TArray<int32> Indices;
		TArray<FVector2D> Coordinates;
		TArray<FVector2D> Shape;
		for (int32 Card = 0; Card < Capacity; ++Card)
		{
			for (int32 Index : {0, 3, 1, 1, 3, 4, 1, 4, 2, 2, 4, 5})
			{
				Indices.Add(Card * 6 + Index);
			}
			for (int32 Index = 0; Index < 6; ++Index)
			{
				Coordinates.Emplace((Index % 3) * 0.5, Index / 3);
				Shape.Emplace(0.78, 0.05);
			}
		}
		LeafMesh->CreateMeshSection(0, LeafPositions, Indices, LeafNormals, Coordinates, Shape, {}, {},
			LeafColors, LeafTangents, false);
	}
	else
	{
		LeafMesh->UpdateMeshSection(0, LeafPositions, LeafNormals, {}, LeafColors, LeafTangents);
	}
	LeafMesh->SetVisibility(true);
}
