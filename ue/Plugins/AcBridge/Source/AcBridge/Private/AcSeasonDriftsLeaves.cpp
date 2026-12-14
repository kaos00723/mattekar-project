#include "AcSeasonDrifts.h"

#include "AcAutumnLeafMesh.h"
#include "AcTerrainGroundCoverage.h"
#include "AcTownWearArtifact.h"
#include "AcWorldStreamer.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Util/AcSeasonVegetation.h"

// The 20 m source window is narrower than a 24 m cell. Even at a
// block corner only four blocks can contribute.
static TArray<uint32, TInlineAllocator<4>> LeafSourceBlocks(FIntPoint Key)
{
	TArray<uint32, TInlineAllocator<4>> Blocks;
	for (int32 X = (Key.X - 1) / 8; X <= FMath::Min((Key.X + 1) / 8, 254); ++X)
	{
		for (int32 Y = (Key.Y - 1) / 8; Y <= FMath::Min((Key.Y + 1) / 8, 254); ++Y)
		{
			Blocks.Add((X << 8) | Y);
		}
	}
	return Blocks;
}

// A neighbour can finish streaming after the ground patch was built.
// Track its standalone and instanced trees independently.
uint8 UAcSeasonDrifts::LeafSourceMask(const UAcWorldStreamer& Streamer, FIntPoint Key)
{
	uint8 Mask = 0;
	for (uint32 Block : LeafSourceBlocks(Key))
	{
		Mask = (Mask << 2) | (Streamer.SceneActors.Contains(Block) ? 1 : 0) |
			(Streamer.SceneryActors.Contains(Block) ? 2 : 0);
	}
	return Mask;
}

static bool HasAutumnCrown(const UStaticMeshComponent& Mesh)
{
	constexpr int32 Index = AcSeasonVegetation::AutumnCrownIndex;
	const FCustomPrimitiveData& Data = Mesh.GetCustomPrimitiveData();
	return Data.Data.IsValidIndex(Index) && Data.Data[Index] > 0.0f && Mesh.GetStaticMesh();
}

void UAcWorldStreamer::VisitAutumnCrowns(uint32 Word, const FBox& Search,
	TFunctionRef<void(UStaticMeshComponent&, const FTransform&, int32)> Visit) const
{
	if (const TArray<TWeakObjectPtr<AActor>>* Actors = SceneActors.Find(Word))
	{
		for (const TWeakObjectPtr<AActor>& Weak : *Actors)
		{
			const AActor* Owner = Weak.Get();
			UStaticMeshComponent* Mesh = Owner ? Cast<UStaticMeshComponent>(Owner->GetRootComponent()) : nullptr;
			if (Mesh && HasAutumnCrown(*Mesh) && Search.IsInside(Mesh->GetComponentLocation()))
			{
				Visit(*Mesh, Mesh->GetComponentTransform(), INDEX_NONE);
			}
		}
	}
	if (AActor* Scenery = SceneryActors.FindRef(Word).Get())
	{
		Scenery->ForEachComponent<UInstancedStaticMeshComponent>(false,
			[&](UInstancedStaticMeshComponent* Trees)
			{
				if (!HasAutumnCrown(*Trees))
				{
					return;
				}
				for (int32 Index : Trees->GetInstancesOverlappingBox(Search, true))
				{
					FTransform Transform = FTransform::Identity;
					if (Trees->GetInstanceTransform(Index, Transform, true))
					{
						Visit(*Trees, Transform, Index);
					}
				}
			});
	}
}

void UAcSeasonDrifts::StartLeaves(UAcWorldStreamer& Streamer, FIntPoint Key, uint32 Word,
	const FVector& Origin, const FAcDriftGround& Ground)
{
	using namespace AcAutumnLeafMesh;
	FPatch Patch;
	static_cast<FAcDriftGround&>(Patch) = Ground;
	Patch.Word = Word;
	constexpr float Size = FPatch::CellCm;
	// Include roots across the cell and block borders. The eligibility flag
	// belongs to the actual outdoor tree, including standalone orchard trees.
	const FBox Search(Origin + FVector(-2000, -Size - 2000, -100000), Origin + FVector(Size + 2000, 2000, 100000));
	auto Add = [&](const UStaticMeshComponent& Mesh, const FTransform& Transform, int32)
	{
		const FVector Local = Transform.GetTranslation() - Origin;
		const FVector Extent = Mesh.GetStaticMesh()->GetBoundingBox().GetExtent() * Transform.GetScale3D().GetAbs();
		const float Radius = FMath::Clamp(static_cast<float>((Extent.X + Extent.Y) * 0.5), 100.0f, 360.0f);
		Patch.Trees.Add({FVector2f(Local.X, -Local.Y), Radius});
	};
	const int32 X = Key.X % 8;
	const int32 Y = Key.Y % 8;
	for (uint32 Block : LeafSourceBlocks(Key))
	{
		Streamer.VisitAutumnCrowns(Block, Search, Add);
	}
	if (Patch.Trees.IsEmpty())
	{
		return;
	}
	constexpr int32 Side = FPatch::ControlSide;
	for (int32 I = 0; I <= Side; ++I)
	{
		for (int32 J = 0; J <= Side; ++J)
		{
			const float U = static_cast<float>(I) / Side;
			const float V = static_cast<float>(J) / Side;
			const FVector Position(FMath::Min((X + U) * 24.0f, 191.99f), FMath::Min((Y + V) * 24.0f, 191.99f),
				Ground.Ground(U, V) * 0.01f);
			float Climate = 0.0f;
			float Snow = 0.0f;
			float Exposure = 1.0f;
			float Road = 0.0f;
			uint8 Type = 0;
			if (Streamer.TrySampleEnvironmentSurface(Word, Position, -1.0f, Climate, Snow, Exposure, Road, Type))
			{
				// A bare verge can be the boundary of grass with mud or
				// marsh, even where there is no painted road.
				FSample& Sample = Patch.Samples[I][J];
				Sample.bTurf = Type == 1 || Type == 3 || Type == 9 || Type == 21;
				Sample.bLand = Sample.bTurf || Type == 4 || Type == 5 || Type == 7 || Type == 8;
				Sample.Path = Type == 4 || Type == 5 || Type == 7 ? 1.0f : Road;
				Sample.Shelter = 1.0f - Exposure;
			}
		}
	}
	Patch.GroundCuts = Streamer.FindTerrainGround(Word);
	Patch.Wear = Streamer.GetTownWear();
	Patch.WearStrength = WearStrength;
	Dispatch(Key, [Patch = MoveTemp(Patch)](FProcMeshSection& Section, TArray<FContact>& OutContacts)
	{
		OutContacts = AcAutumnLeafMesh::Build(Patch, Section);
	});
}

float UAcWorldStreamer::LeafScuffLevel(const FVector& Feet, float Visible) const
{
	return SeasonDrifts ? SeasonDrifts->LeafScuffLevel(Feet, Visible) : 0.0f;
}

float UAcWorldStreamer::LeafLitterLevel(const FVector& GroundUe, float RadiusCm, float Visible,
	float& OutTurn) const
{
	if (!SeasonDrifts)
	{
		OutTurn = 0.5f;
		return 0.0f;
	}
	return SeasonDrifts->LeafLitterLevel(GroundUe, RadiusCm, Visible, OutTurn);
}

float UAcSeasonDrifts::LeafScuffLevel(const FVector& Feet, float Visible) const
{
	if (!bAutumn || Visible <= 0.0f)
	{
		return 0.0f;
	}
	// At most once per stride. A foot can overlap both sides of a cell seam.
	float Level = 0.0f;
	for (const TPair<FIntPoint, FCell>& Pair : Cells)
	{
		const FCell& Cell = Pair.Value;
		const UStaticMeshComponent* Mesh = Cell.Mesh.Get();
		const AActor* Terrain = Cell.Terrain.Get();
		if (!Mesh || !Terrain || Terrain->IsHidden() || !Mesh->IsRegistered() || !Mesh->IsVisible() ||
			Mesh->bHiddenInGame || Mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(Feet) > FMath::Square(55.0))
		{
			continue;
		}
		const FVector3f Local(Mesh->GetComponentTransform().InverseTransformPosition(Feet));
		Level += AcAutumnLeafMesh::ScuffLevel(Cell.LeafContacts, Local, Visible);
	}
	return FMath::Min(1.0f, Level);
}

float UAcSeasonDrifts::LeafLitterLevel(const FVector& GroundUe, float RadiusCm, float Visible,
	float& OutTurn) const
{
	OutTurn = 0.5f;
	if (!bAutumn || Visible <= 0.0f || RadiusCm <= 0.0f)
	{
		return 0.0f;
	}
	const double PadSquared = FMath::Square(static_cast<double>(RadiusCm) + 55.0);
	float Level = 0.0f;
	float TurnSum = 0.0f;
	for (const TPair<FIntPoint, FCell>& Pair : Cells)
	{
		const FCell& Cell = Pair.Value;
		const UStaticMeshComponent* Mesh = Cell.Mesh.Get();
		const AActor* Terrain = Cell.Terrain.Get();
		if (!Mesh || !Terrain || Terrain->IsHidden() || !Mesh->IsRegistered() || !Mesh->IsVisible() ||
			Mesh->bHiddenInGame || Mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(GroundUe) > PadSquared)
		{
			continue;
		}
		const FVector3f Local(Mesh->GetComponentTransform().InverseTransformPosition(GroundUe));
		float CellTurn = 0.5f;
		const float CellLevel = AcAutumnLeafMesh::LitterLevel(Cell.LeafContacts, Local, RadiusCm, Visible, CellTurn);
		if (CellLevel > 0.0f)
		{
			Level += CellLevel;
			TurnSum += CellTurn * CellLevel;
			if (Level >= 1.0f)
			{
				break;
			}
		}
	}
	OutTurn = Level > 0.0f ? TurnSum / Level : 0.5f;
	return FMath::Min(1.0f, Level);
}
