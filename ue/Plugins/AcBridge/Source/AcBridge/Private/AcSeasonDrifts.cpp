#include "AcSeasonDrifts.h"

#include "AcSeasonAssets.h"
#include "AcSeasonTypes.h"
#include "AcAssetLibrary.h"
#include "AcAutumnLeafMesh.h"
#include "AcBridgeLog.h"
#include "AcBridgeSubsystem.h"
#include "AcHoltburgDetailMesh.h"
#include "AcTerrainGroundCoverage.h"
#include "AcTownWearArtifact.h"
#include "AcWinterDriftMesh.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerTurfDials.h"
#include "Async/Async.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"
#include "MeshDescription.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshResources.h"
#include "Util/AcMeshCollision.h"
#include "Util/AcSeasonTerrainCover.h"
#include "Util/AcTerrainMath.h"

struct FAcSeasonDriftResult
{
	AcHoltburgDetailMesh::FRenderData RenderData;
	TArray<AcAutumnLeafMesh::FContact> LeafContacts;
	int32 Triangles = 0;
};

static constexpr int32 DriftTriangleBudget = 96000;
static constexpr double DriftRadius = 6600.0;
static constexpr double DriftRetainRadius = 8000.0;

void UAcSeasonDrifts::RegisterFixture(AActor& Fixture)
{
	Fixtures.RemoveAllSwap([](const TWeakObjectPtr<AActor>& Item) { return !Item.IsValid(); });
	Fixtures.AddUnique(&Fixture);
	if (bAutumn)
	{
		return;
	}
	// A mirrored well can arrive after the surrounding land cell is already built.
	// Refresh just its neighbours, including any pending requests.
	for (auto It = Cells.CreateIterator(); It; ++It)
	{
		const AActor* Terrain = It.Value().Terrain.Get();
		if (!Terrain)
		{
			continue;
		}
		const FVector Local = Fixture.GetActorLocation() - Terrain->GetActorLocation();
		constexpr float Size = AcWinterDriftMesh::CellCm;
		if (FMath::Abs(Local.X - (It.Key().X % 8 + 0.5) * Size) <= Size / 2 + 500 &&
			FMath::Abs(Local.Y + (It.Key().Y % 8 + 0.5) * Size) <= Size / 2 + 500)
		{
			if (UStaticMeshComponent* Mesh = It.Value().Mesh.Get())
			{
				Mesh->DestroyComponent();
			}
			Triangles -= It.Value().Triangles;
			It.RemoveCurrent();
		}
	}
}

void UAcSeasonDrifts::Reset()
{
	for (const TPair<FIntPoint, FCell>& Pair : Cells)
	{
		if (UStaticMeshComponent* Mesh = Pair.Value.Mesh.Get())
		{
			Mesh->DestroyComponent();
		}
	}
	Cells.Reset();
	Triangles = 0;
}

static uint32 DriftBlock(FIntPoint Key)
{
	return static_cast<uint32>((Key.X / 8) << 8 | (Key.Y / 8));
}

void UAcSeasonDrifts::Tick(UAcWorldStreamer& Streamer, const FVector& Viewer, EAcSeason Season)
{
	const bool bWinter = Season == EAcSeason::Winter;
	const bool bLeaves = Season == EAcSeason::Autumn;
	// Only snow changes shape with the surface tier. Leaves keep their
	// geometry and the resident material refresh swaps their weather variant.
	const bool bNeedsRelief = bWinter && Streamer.Assets && Streamer.Assets->GetSurfaceShaderTier() >= 2;
	const float TrafficWear = AcWorldStreamerTurf::TrafficWear();
	if ((!bWinter && !bLeaves) || bLeaves != bAutumn || bNeedsRelief != bRelief || TrafficWear != WearStrength)
	{
		Reset();
		bAutumn = bLeaves;
		bRelief = bNeedsRelief;
		WearStrength = TrafficWear;
	}
	if ((!bWinter && !bAutumn) || !Streamer.Subsystem)
	{
		return;
	}
	UWorld* World = Streamer.Subsystem->GetWorld();
	if (!World)
	{
		return;
	}
	if (bAutumn && !Leaves)
	{
		const FSoftObjectPath Path(AcSeasonAssets::AutumnLeaves);
		if (!LeafLoad.IsRequested())
		{
			LeafLoad.Request({Path});
		}
		if (LeafLoad.IsComplete())
		{
			Leaves = Cast<UMaterialInterface>(Path.ResolveObject());
		}
	}
	if (bWinter && !bTriedMaterial)
	{
		bTriedMaterial = true;
		if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, AcSeasonAssets::WinterDriftMaterial))
		{
			Material = UMaterialInstanceDynamic::Create(Master, this);
		}
	}
	if ((bWinter && !Material) || (bAutumn && !Leaves))
	{
		return;
	}
	// All patches share a single window. SetSnowAccumulationBuffer updates terrain
	// components as the targets swap. Seed the first patch after a gap as well.
	if (bWinter && Triangles == 0)
	{
		if (Streamer.SnowAccumulationTexture)
		{
			Material->SetTextureParameterValue(TEXT("SnowDepthBuffer"), Streamer.SnowAccumulationTexture);
		}
		Material->SetVectorParameterValue(TEXT("SnowBufferScale"), Streamer.SnowAccumulationScale);
		Material->SetVectorParameterValue(TEXT("SnowBufferOffset"), Streamer.SnowAccumulationOffset);
	}
	// Keys stay in the absolute AC grid even when the UE origin rebases.
	const FVector Absolute = Viewer + FVector(World->OriginLocation);
	const FVector2D Position(Absolute.X, -Absolute.Y);
	constexpr double Size = AcWinterDriftMesh::CellCm;
	auto DistanceSquared = [&](FIntPoint Key)
	{
		return (FVector2D((Key.X + 0.5) * Size, (Key.Y + 0.5) * Size) - Position).SizeSquared();
	};
	const bool bCheckSources = bAutumn && ResidencyRevision != Streamer.GetResidencyRevision();
	ResidencyRevision = Streamer.GetResidencyRevision();
	for (auto It = Cells.CreateIterator(); It; ++It)
	{
		const FCell& Cell = It.Value();
		if (!Cell.Terrain.IsValid() || Streamer.TerrainActors.FindRef(DriftBlock(It.Key())) != Cell.Terrain ||
			(bCheckSources && Cell.LeafSources != LeafSourceMask(Streamer, It.Key())) ||
			DistanceSquared(It.Key()) > FMath::Square(bAutumn ? 5900.0 : DriftRetainRadius))
		{
			if (UStaticMeshComponent* Mesh = Cell.Mesh.Get())
			{
				Mesh->DestroyComponent();
			}
			Triangles -= Cell.Triangles;
			It.RemoveCurrent();
		}
	}
	if (InFlight >= 2 || Triangles >= DriftTriangleBudget)
	{
		return;
	}
	const FIntPoint Center(FMath::FloorToInt(Position.X / Size), FMath::FloorToInt(Position.Y / Size));
	// The last leaves fade at 32 m. Include the cell half-diagonal.
	double Nearest = FMath::Square(bAutumn ? 5000.0 : DriftRadius);
	FIntPoint Best = FIntPoint::ZeroValue;
	AActor* Terrain = nullptr;
	for (int32 X = Center.X - 3; X <= Center.X + 3; ++X)
	{
		for (int32 Y = Center.Y - 3; Y <= Center.Y + 3; ++Y)
		{
			const FIntPoint Key(X, Y);
			const double Distance = DistanceSquared(Key);
			if (Distance >= Nearest || X < 0 || Y < 0 || X >= 255 * 8 || Y >= 255 * 8 || Cells.Contains(Key))
			{
				continue;
			}
			const uint32 Word = DriftBlock(Key);
			AActor* Candidate = Streamer.TerrainActors.FindRef(Word).Get();
			if (!Candidate || Streamer.UsesDatOutdoors(Word) ||
				(Streamer.BlockHasSceneObjects(Word) && !Streamer.SceneActors.Contains(Word)) ||
				(Streamer.BlockHasScenery(Word) && !Streamer.SceneryActors.Contains(Word)))
			{
				continue;
			}
			Terrain = Candidate;
			Best = Key;
			Nearest = Distance;
		}
	}
	if (Terrain)
	{
		Start(Streamer, Best, DriftBlock(Best), *Terrain);
	}
}

// Slice the underlying placement at shin height. This follows the actual walls
// (including projecting decks) and leaves gaps for doors. Detailed authored
// meshes never need CPU buffers. Fall back to the bounds on an unreadable shell.
static bool GatherDriftWalls(AcWinterDriftMesh::FPatch& Patch, const FVector& Origin,
	const UStaticMesh& Mesh, const FTransform& Transform)
{
	const FStaticMeshRenderData* Render = Mesh.GetRenderData();
	if (!Mesh.bAllowCPUAccess || !Render || Render->LODResources.IsEmpty() || Render->CurrentFirstLODIdx != 0)
	{
		return false;
	}
	const FStaticMeshLODResources& Lod = Render->LODResources[0];
	const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
	if (!Positions.GetAllowCPUAccess() || !Positions.GetVertexData() || !Lod.IndexBuffer.GetAllowCPUAccess() ||
		Lod.IndexBuffer.GetNumIndices() > 60000)
	{
		return false;
	}
	const int32 Before = Patch.Banks.Num();
	const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
	const double Slice = Transform.GetTranslation().Z + 48.0;
	for (int32 Index = 0; Index + 2 < Indices.Num() && Patch.Banks.Num() < 1024; Index += 3)
	{
		FVector Points[3] = {FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector};
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			Points[Corner] = Transform.TransformPosition(FVector(Positions.VertexPosition(Indices[Index + Corner])));
		}
		FVector2f Hits[2] = {FVector2f::ZeroVector, FVector2f::ZeroVector};
		int32 Count = 0;
		for (int32 Edge = 0; Edge < 3; ++Edge)
		{
			const FVector& A = Points[Edge];
			const FVector& B = Points[(Edge + 1) % 3];
			if ((A.Z < Slice) != (B.Z < Slice))
			{
				const FVector Hit = FMath::Lerp(A, B, (Slice - A.Z) / (B.Z - A.Z)) - Origin;
				Hits[Count++] = FVector2f(Hit.X, -Hit.Y);
			}
		}
		if (Count == 2 && (Hits[0] - Hits[1]).SizeSquared() > 4.0f)
		{
			Patch.Banks.Add({Hits[0], Hits[1], 190.0f, 44.0f, false, 18.0f});
		}
	}
	return Patch.Banks.Num() > Before;
}

static void GatherDriftFootprint(AcWinterDriftMesh::FPatch& Patch, const FVector& Origin,
	const FTransform& Transform, const UStaticMesh& Mesh, bool bScenery)
{
	const FBox Box = Mesh.GetBoundingBox();
	const FVector Extent = Box.GetExtent() * Transform.GetScale3D().GetAbs();
	const double Short = FMath::Min(Extent.X, Extent.Y);
	const double Long = FMath::Max(Extent.X, Extent.Y);
	const bool bRail = !bScenery && Long > 80.0 && Short < 25.0 && Extent.Z >= 25.0 && Extent.Z < 90.0;
	if ((!bRail && Extent.Z < 38.0) || Extent.GetMax() > 4800.0)
	{
		return;
	}
	auto Plan = [&](FVector Local)
	{
		const FVector Position = Transform.TransformPosition(Local) - Origin;
		return FVector2f(Position.X, -Position.Y);
	};
	const FVector2f Center = bScenery ? Plan(FVector::ZeroVector) : Plan(Box.GetCenter());
	const float U = FMath::Clamp(Center.X / AcWinterDriftMesh::CellCm, 0.0f, 1.0f);
	const float V = FMath::Clamp(Center.Y / AcWinterDriftMesh::CellCm, 0.0f, 1.0f);
	const double Bottom = Transform.TransformPosition(Box.GetCenter()).Z - Extent.Z - Origin.Z;
	const float Ground = Patch.Ground(U, V);
	if (Bottom > Ground + 45.0 || Bottom + Extent.Z * 2.0 < Ground + 50.0)
	{
		return;
	}
	// Roof wind is from (-X,-Y) in UE, so snow collects downwind to
	// the south-east in the AC plane. Adjacent spans share one low bank.
	const FVector2f Lee(0.7071f, -0.7071f);
	const FVector2f X = Plan(Box.GetCenter() + FVector(Box.GetExtent().X, 0, 0)) - Center;
	const FVector2f Y = Plan(Box.GetCenter() + FVector(0, Box.GetExtent().Y, 0)) - Center;
	if (bRail || (!bScenery && Short < 85.0 && Long >= 175.0))
	{
		const FVector2f Axis = Extent.X > Extent.Y ? X : Y;
		Patch.Banks.Add({Center - Axis, Center + Axis, 164.0f, 31.0f, true, bRail ? 13.0f : 0.0f});
		return;
	}
	if (bScenery || Long < 175.0)
	{
		// The pivot is at the trunk. A spreading crown must not grow a crown-sized bank.
		const bool bTrunk = bScenery && Extent.Z > 145.0;
		const float Reach = bTrunk ? 41.0f : FMath::Min(95.0f, static_cast<float>(Long));
		const FVector2f Across(0.58f * Reach, 0.58f * Reach);
		const FVector2f Apron = Center + Lee * (Reach + 15.0f);
		const float Depth = bTrunk ? 32.0f : FMath::Min(29.0f, 4.0f + 0.32f * Reach);
		Patch.Banks.Add({Apron - Across, Apron + Across, 120.0f + 0.52f * Reach, Depth});
		return;
	}
	if (Short > 130.0 && GatherDriftWalls(Patch, Origin, Mesh, Transform))
	{
		return;
	}
	const FVector2f Corners[] = {Center - X - Y, Center + X - Y, Center + X + Y, Center - X + Y};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVector2f A = Corners[Index];
		const FVector2f B = Corners[(Index + 1) % 4];
		Patch.Banks.Add({A, B, 172.0f, 23.0f});
		Patch.Banks.Add({A, A, 205.0f, 39.0f});
	}
}

void UAcSeasonDrifts::Start(UAcWorldStreamer& Streamer, FIntPoint Key, uint32 Word, AActor& Terrain)
{
	using namespace AcWinterDriftMesh;
	FCell& Cell = Cells.Add(Key);
	Cell.Terrain = &Terrain;
	Cell.Request = NextRequest++;
	if (bAutumn)
	{
		Cell.LeafSources = LeafSourceMask(Streamer, Key);
	}
	FPatch Patch;
	const int32 X = Key.X % 8;
	const int32 Y = Key.Y % 8;
	const FVector Offset(X * CellCm, -Y * CellCm, 0.0);
	const FVector Origin = Terrain.GetActorLocation() + Offset;
	Patch.Origin = FVector2f(Key.X * CellCm, Key.Y * CellCm);
	Patch.bSplit = AcTerrainMath::AcSplitDir(Key.X / 8, Key.Y / 8, X, Y);
	Patch.bRelief = bRelief;
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		if (!Streamer.GetTerrainHeightAtAcCm(Patch.Origin.X + (Corner & 1) * CellCm,
			Patch.Origin.Y + (Corner >> 1) * CellCm, Patch.Heights[Corner]))
		{
			return;
		}
	}
	const float Rise = FMath::Max(FMath::Abs(Patch.Heights[3] - Patch.Heights[0]),
		FMath::Abs(Patch.Heights[2] - Patch.Heights[1]));
	if (Rise > 0.65f * CellCm)
	{
		return;
	}
	if (bAutumn)
	{
		if (!Streamer.IsWinterClimateProtected(Word))
		{
			StartLeaves(Streamer, Key, Word, Origin, Patch);
		}
		return;
	}
	// Sample the same terrain control grid used for surface weather (roads,
	// coverage and regional snow exemptions), once per patch at control density.
	bool bCovered = false;
	for (int32 I = 0; I <= ControlSide; ++I)
	{
		for (int32 J = 0; J <= ControlSide; ++J)
		{
			const float U = static_cast<float>(I) / ControlSide;
			const float V = static_cast<float>(J) / ControlSide;
			const FVector Position(FMath::Min((X + U) * 24.0f, 191.99f),
				FMath::Min((Y + V) * 24.0f, 191.99f), Patch.Ground(U, V) * 0.01f);
			float Climate = 0.0f;
			float Cover = 0.0f;
			float Road = 0.0f;
			float WeatherExposure = 0.0f;
			uint8 Type = 0;
			// The weather probe also reports permanent ice and snow. Only
			// terrain with seasonal affinity should gain a new shell.
			if (Streamer.TrySampleEnvironmentSurface(Word, Position, -1.0f, Climate, Cover, WeatherExposure, Road, Type) &&
				AcSeasonTerrainCover::Winter(Type) > 0.0f)
			{
				Patch.GroundType[I][J] = Type;
				Patch.Load[I][J] = Streamer.SampleWinterLoad(Word, Position) *
					FMath::SmoothStep(0.28f, 0.78f, Cover) * (1.0f - FMath::SmoothStep(0.12f, 0.52f, Road));
				bCovered |= Patch.Load[I][J] > 0.0f;
			}
		}
	}
	if (!bCovered)
	{
		return;
	}
	const FBox Search(Origin + FVector(-400, -CellCm - 400, -100000), Origin + FVector(CellCm + 400, 400, 100000));
	auto Gather = [&](const TArray<TWeakObjectPtr<AActor>>& Actors)
	{
		for (const TWeakObjectPtr<AActor>& Weak : Actors)
		{
			const AActor* Owner = Weak.Get();
			const UStaticMeshComponent* Root = Owner ? Cast<UStaticMeshComponent>(Owner->GetRootComponent()) : nullptr;
			if (Root && Root->GetStaticMesh() && Search.Intersect(Root->Bounds.GetBox()))
			{
				GatherDriftFootprint(Patch, Origin, Root->GetComponentTransform(), *Root->GetStaticMesh(), false);
			}
		}
	};
	Gather(Fixtures);
	if (const TArray<TWeakObjectPtr<AActor>>* Actors = Streamer.SceneActors.Find(Word))
	{
		Gather(*Actors);
	}
	if (AActor* Scenery = Streamer.SceneryActors.FindRef(Word).Get())
	{
		Scenery->ForEachComponent<UHierarchicalInstancedStaticMeshComponent>(false,
			[&](UHierarchicalInstancedStaticMeshComponent* Instances)
			{
				if (const UStaticMesh* Mesh = Instances->GetStaticMesh())
				{
					for (int32 Instance : Instances->GetInstancesOverlappingBox(Search, true))
					{
						FTransform Transform = FTransform::Identity;
						if (Instances->GetInstanceTransform(Instance, Transform, true))
						{
							GatherDriftFootprint(Patch, Origin, Transform, *Mesh, true);
						}
					}
				}
			});
	}
	if (Patch.Banks.IsEmpty() && !bRelief)
	{
		return;
	}
	// The weather probe samples the raw summer canopy at grid corners. Take the
	// same winter plane as the terrain once per patch, including bare-crown release.
	if (!Streamer.SetWinterDriftShelter(Word, X, Y, Patch))
	{
		return;
	}

	const TSharedPtr<const FAcTerrainGroundCoverage> Ground = Streamer.FindTerrainGround(Word);
	const TSharedPtr<const FAcTownWearArtifact> Wear = Streamer.GetTownWear();
	Dispatch(Key, [Patch = MoveTemp(Patch), Ground, Offset, Wear, Word, Strength = WearStrength]
		(FProcMeshSection& Section, TArray<AcAutumnLeafMesh::FContact>&) mutable
	{
		// The 1.5 m weather grid can skip an entire doorway spur. Sample the
		// immutable town map at drift vertices on the worker, alongside cuts.
		const FAcTownWearArtifact::FBlock* Block = Wear ? Wear->Find(Word) : nullptr;
		const bool bWorn = Block && !Block->Pixels.IsEmpty() && Strength > 0.0f;
		if (Ground || bWorn)
		{
			constexpr int32 Count = (Side + 1) * (Side + 1);
			Patch.Cuts.Reserve(Ground ? Count : 0);
			Patch.TownWear.Reserve(bWorn ? Count : 0);
			for (int32 J = 0; J <= Side; ++J)
			{
				for (int32 I = 0; I <= Side; ++I)
				{
					const double East = Offset.X + I * (CellCm / Side);
					const double North = -Offset.Y + J * (CellCm / Side);
					if (Ground)
					{
						Patch.Cuts.Add(!Ground->Contains(East, North));
					}
					if (bWorn)
					{
						// The last vertex lies on the exclusive block boundary.
						constexpr double Edge = 8.0 * CellCm - 0.01;
						Patch.TownWear.Add(Strength * Wear->Sample(Word, FMath::Min(East, Edge), FMath::Min(North, Edge)));
					}
				}
			}
		}
		Build(Patch, Section);
	});
}

void UAcSeasonDrifts::Dispatch(FIntPoint Key, FBuilder BuildSection)
{
	++InFlight;
	TWeakObjectPtr<UAcSeasonDrifts> WeakThis(this);
	Async(EAsyncExecution::ThreadPool, [WeakThis, Key, Request = Cells.FindChecked(Key).Request,
		BuildSection = MoveTemp(BuildSection)]() mutable
	{
		TSharedRef<FAcSeasonDriftResult> Result = MakeShared<FAcSeasonDriftResult>();
		FProcMeshSection Section;
		BuildSection(Section, Result->LeafContacts);
		Result->Triangles = Section.ProcIndexBuffer.Num() / 3;
		FMeshDescription Description;
		if (Result->Triangles && AcHoltburgDetailMesh::BuildDescription(MakeArrayView(&Section, 1), Description))
		{
			Result->RenderData = AcHoltburgDetailMesh::BuildRenderData(Description, 1);
		}
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Key, Request, Result]()
		{
			if (UAcSeasonDrifts* Drifts = WeakThis.Get())
			{
				Drifts->Finish(Key, Request, *Result);
			}
		});
	});
}

void UAcSeasonDrifts::Finish(FIntPoint Key, uint64 Request, FAcSeasonDriftResult& Result)
{
	--InFlight;
	FCell* Cell = Cells.Find(Key);
	// A worker may finish after a toggle, teleport or terrain replacement.
	UMaterialInterface* Surface = bAutumn ? Leaves.Get() : Material.Get();
	if (!Cell || Cell->Request != Request || !Result.RenderData.IsValid() || !Surface ||
		Triangles + Result.Triangles > DriftTriangleBudget)
	{
		return;
	}
	AActor* Terrain = Cell->Terrain.Get();
	USceneComponent* Root = Terrain ? Terrain->GetRootComponent() : nullptr;
	if (!Root)
	{
		return;
	}
	UStaticMesh* Mesh = AcHoltburgDetailMesh::Create(this, MoveTemp(Result.RenderData), {Surface}, false);
	if (!Mesh)
	{
		return;
	}
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Terrain, NAME_None, RF_Transient);
	Component->SetupAttachment(Root);
	Component->SetMobility(Root->Mobility);
	Component->SetRelativeLocation(FVector(Key.X % 8 * AcWinterDriftMesh::CellCm, -(Key.Y % 8) * AcWinterDriftMesh::CellCm, 0));
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	// The terrain receives the same shadows. A second shadow caster a few
	// centimetres above it leaves faceted self-shadows across the shallow rolls.
	Component->SetCastShadow(false);
	Component->SetCanEverAffectNavigation(false);
	Component->SetAffectDistanceFieldLighting(false);
	Component->SetAffectDynamicIndirectLighting(false);
	Component->ComponentTags.Add(bAutumn ? AcAutumnLeafMesh::ComponentTag : FName(TEXT("MattekarWinterDrift")));
	AcUtil::OptOutOfCameraCollision(*Component);
	Component->SetStaticMesh(Mesh);
	Component->SetMaterial(0, Surface);
	if (bAutumn)
	{
		if (UAcWorldStreamer* Streamer = GetTypedOuter<UAcWorldStreamer>())
		{
			Streamer->ApplySurfaceWeatherMaterials(Component, DriftBlock(Key));
		}
	}
	Component->RegisterComponent();
	Cell->Mesh = Component;
	Cell->LeafContacts = MoveTemp(Result.LeafContacts);
	Cell->Triangles = Result.Triangles;
	Triangles += Result.Triangles;
	UE_LOG(LogAcWorldStream, Verbose, TEXT("%s drifts: cell %d,%d added %d triangles, %d resident, relief=%d"),
		bAutumn ? TEXT("Autumn") : TEXT("Winter"), Key.X, Key.Y, Result.Triangles, Triangles, bRelief);
}
