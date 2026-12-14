#include "AcHoltburgPreviewLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "Math/Box.h"
#include "Math/IntVector.h"
#include "Math/RandomStream.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

// Copy the host's wind frame so each tapered shoot stays seated.
static void AddWinterShoot(FMeshDescription& Wood, FVertexInstanceID Parent, FPolygonGroupID Slot,
	const FVector3f& Root, const FVector3f& Tip, float Radius, float Taper = 0.16f)
{
	FStaticMeshAttributes Attributes(Wood);
	const FVector3f Axis = (Tip - Root).GetSafeNormal();
	const FVector3f Right = FVector3f::CrossProduct(Axis, FVector3f::UpVector).GetSafeNormal();
	const FVector3f Up = FVector3f::CrossProduct(Right, Axis);
	constexpr int32 Sides = 4;
	FVertexInstanceID Rings[2][Sides];
	for (int32 Ring = 0; Ring < 2; ++Ring)
	{
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			const float Angle = Index * UE_HALF_PI;
			const FVector3f Normal = Right * FMath::Cos(Angle) + Up * FMath::Sin(Angle);
			const FVertexID Vertex = Wood.CreateVertex();
			Attributes.GetVertexPositions()[Vertex] = Ring ? Tip + Normal * (Taper * Radius) : Root + Normal * Radius;
			const FVertexInstanceID Point = Wood.CreateVertexInstance(Vertex);
			Rings[Ring][Index] = Point;
			Attributes.GetVertexInstanceNormals()[Point] = Normal;
			Attributes.GetVertexInstanceTangents()[Point] = Axis;
			Attributes.GetVertexInstanceBinormalSigns()[Point] = 1.0f;
			Attributes.GetVertexInstanceColors()[Point] = Attributes.GetVertexInstanceColors()[Parent];
			TVertexInstanceAttributesRef<FVector2f> Coordinates = Attributes.GetVertexInstanceUVs();
			for (int32 Channel = 0; Channel < Coordinates.GetNumChannels(); ++Channel)
			{
				Coordinates.Set(Point, Channel, Coordinates.Get(Parent, Channel));
			}
		}
	}
	for (int32 Index = 0; Index < Sides; ++Index)
	{
		const int32 Next = (Index + 1) % Sides;
		const FVertexInstanceID First[] = {Rings[0][Index], Rings[0][Next], Rings[1][Index]};
		const FVertexInstanceID Second[] = {Rings[1][Index], Rings[0][Next], Rings[1][Next]};
		Wood.CreateTriangle(Slot, First);
		Wood.CreateTriangle(Slot, Second);
	}
}

// The two sizes share a spreading crown. Grow short sprays from separated
// points on its outer wood, away from the trunk. The original detached fringe
// forms long, straight needles once the leaf cards are gone.
static void ForkWinterTwin(FMeshDescription& Wood)
{
	const TVertexAttributesRef<FVector3f> Positions = FStaticMeshAttributes(Wood).GetVertexPositions();
	TArray<FVertexID> Points;
	for (const FVertexID Vertex : Wood.Vertices().GetElementIDs())
	{
		Points.Add(Vertex);
	}
	Points.Sort([&Positions](FVertexID A, FVertexID B) { return Positions[A].SizeSquared2D() > Positions[B].SizeSquared2D(); });
	const float Radius = Positions[Points[0]].Size2D();
	FRandomStream Stream(8143);
	TArray<FVector3f> Roots;
	for (const FVertexID Vertex : Points)
	{
		const FVector3f P = Positions[Vertex];
		if (P.Size2D() < 0.34f * Radius)
		{
			break;
		}
		if (Roots.ContainsByPredicate([&](const FVector3f& Root)
			{ return FVector3f::DistSquared(Root, P) < FMath::Square(0.13f * Radius); }))
		{
			continue;
		}
		Roots.Add(P);
		const FVertexInstanceID Parent = Wood.GetVertexVertexInstances(Vertex)[0];
		const FPolygonGroupID Slot = Wood.GetTrianglePolygonGroup(Wood.GetVertexConnectedTriangles(Vertex)[0]);
		const FVector3f Out = P.GetSafeNormal2D();
		const FVector3f Side(-Out.Y, Out.X, 0.0f);
		const FVector3f Up = FVector3f::UpVector;
		const float Length = Radius * Stream.FRandRange(0.35f, 0.70f);
		const FVector3f Direction = Out + Side * Stream.FRandRange(-0.75f, 0.75f) + Up * Stream.FRandRange(-0.30f, 0.6f);
		const FVector3f Elbow = P + Direction * (0.40f * Length);
		AddWinterShoot(Wood, Parent, Slot, P, Elbow, Length * 0.035f, 0.62f);
		for (int32 Fork = -1; Fork <= 1; ++Fork)
		{
			const FVector3f Branch = Direction + Side * (Fork * 0.78f) + Up * Stream.FRandRange(-0.72f, 0.62f);
			const FVector3f Joint = Elbow + Length * Stream.FRandRange(0.22f, 0.38f) * Branch;
			AddWinterShoot(Wood, Parent, Slot, Elbow, Joint, Length * 0.019f, 0.55f);
			for (int32 Shoot = 0; Shoot < 2; ++Shoot)
			{
				const FVector3f Bend = Branch + Side * (Shoot - 0.5f) + Up * Stream.FRandRange(-0.68f, 0.4f);
				const FVector3f End = Joint + Length * Stream.FRandRange(0.10f, 0.24f) * Bend;
				AddWinterShoot(Wood, Parent, Slot, Joint, End, Length * 0.011f, 0.55f);
				AddWinterShoot(Wood, Parent, Slot, End, End + Length * 0.15f * (Bend + Up * 0.58f), Length * 0.007f);
				AddWinterShoot(Wood, Parent, Slot, End, End + Length * 0.12f * (Bend - Side), Length * 0.006f);
			}
		}
	}
}

// Four small atlas trees end at six straight poles. Their forks are painted on leaves.
static void ForkWinterPole(FMeshDescription& Wood, const TArray<FTriangleID>& Pole)
{
	const FVertexInstanceID Parent = Wood.GetTriangleVertexInstances(Pole[0])[0];
	const FPolygonGroupID Slot = Wood.GetTrianglePolygonGroup(Pole[0]);
	const TVertexAttributesRef<FVector3f> Positions = FStaticMeshAttributes(Wood).GetVertexPositions();
	// Each pole has three five-sided rings. Find the two end centres by
	// height instead of depending on the importer's vertex numbering.
	TSet<FVertexID> Vertices;
	for (const FTriangleID Face : Pole)
	{
		for (const FVertexID Point : Wood.GetTriangleVertices(Face))
		{
			Vertices.Add(Point);
		}
	}
	TArray<FVertexID> Ordered = Vertices.Array();
	if (Ordered.Num() != 15)
	{
		return;
	}
	Ordered.Sort([&Positions](FVertexID A, FVertexID B) { return Positions[A].Z < Positions[B].Z; });
	FVector3f Base = FVector3f::ZeroVector;
	FVector3f Tip = FVector3f::ZeroVector;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		Base += Positions[Ordered[Index]] * 0.2f;
		Tip += Positions[Ordered[Index + 10]] * 0.2f;
	}
	const FVector3f Axis = Tip - Base;
	const FVector3f Side = FVector3f::CrossProduct(Axis, FVector3f::UpVector).GetSafeNormal();
	const float Length = Axis.Size();
	for (float Sign = -1.0f; Sign <= 1.0f; Sign += 2.0f)
	{
		const FVector3f Seat = Base + Axis * (0.57f + Sign * 0.11f);
		const FVector3f Elbow = Seat + Axis * 0.19f + Side * (Sign * Length * 0.18f);
		const FVector3f End = Elbow + Axis * 0.22f + Side * (Sign * Length * 0.08f);
		AddWinterShoot(Wood, Parent, Slot, Seat, Elbow, Length * 0.014f);
		AddWinterShoot(Wood, Parent, Slot, Elbow, End, Length * 0.007f);
		AddWinterShoot(Wood, Parent, Slot, Elbow, End + (Tip - End) * 0.48f, Length * 0.006f);
	}
}

// Keep only wood shells spatially attached to the trunk within AttachmentToleranceCm (#8230).
// Shells that meet a parent cylinder mid-face are kept via point-to-triangle distance; detached
// twigs and floating remnants left after leaf removal are pruned.
static void PruneDetachedWinterWood(const FMeshDescription& Wood, const TArray<TArray<FTriangleID>>& Groups,
	float AttachmentToleranceCm, TArray<FTriangleID>& OutRemove)
{
	if (AttachmentToleranceCm <= 0.0f || Groups.Num() <= 1)
	{
		return;
	}
	const TVertexAttributesConstRef<FVector3f> Positions = Wood.GetVertexPositions();
	struct FWoodShell
	{
		FBox3f Bounds = FBox3f(ForceInit);
		TArray<FVector3f> Points;
		TArray<FVector3f> TriangleVertices;
		int32 FaceCount = 0;
	};
	TArray<FWoodShell> Shells;
	Shells.Reserve(Groups.Num());
	float BaseZ = FLT_MAX;
	int32 TrunkIndex = 0;
	int32 LargestFaceCount = -1;
	TSet<FVertexID> SeenVertices;
	for (int32 GroupIndex = 0; GroupIndex < Groups.Num(); ++GroupIndex)
	{
		const TArray<FTriangleID>& Group = Groups[GroupIndex];
		FWoodShell Shell;
		Shell.FaceCount = Group.Num();
		Shell.TriangleVertices.Reserve(Group.Num() * 3);
		SeenVertices.Reset();
		for (const FTriangleID Face : Group)
		{
			for (const FVertexID Vertex : Wood.GetTriangleVertices(Face))
			{
				const FVector3f Position = Positions[Vertex];
				Shell.TriangleVertices.Add(Position);
				Shell.Bounds += Position;
				bool bAlreadySeen = false;
				SeenVertices.Add(Vertex, &bAlreadySeen);
				if (!bAlreadySeen)
				{
					Shell.Points.Add(Position);
				}
			}
		}
		if (Shell.Bounds.IsValid && Shell.Bounds.Min.Z < BaseZ)
		{
			BaseZ = Shell.Bounds.Min.Z;
		}
		if (Shell.FaceCount > LargestFaceCount)
		{
			LargestFaceCount = Shell.FaceCount;
			TrunkIndex = GroupIndex;
		}
		Shells.Add(MoveTemp(Shell));
	}

	const float CellSize = FMath::Max(50.0f, AttachmentToleranceCm * 4.0f);
	const float ToleranceSquared = AttachmentToleranceCm * AttachmentToleranceCm;
	TMap<FIntVector, TArray<int32>> Grid;
	for (int32 Index = 0; Index < Shells.Num(); ++Index)
	{
		const FBox3f Expanded = Shells[Index].Bounds.ExpandBy(AttachmentToleranceCm);
		const FIntVector MinCell(
			FMath::FloorToInt32(Expanded.Min.X / CellSize),
			FMath::FloorToInt32(Expanded.Min.Y / CellSize),
			FMath::FloorToInt32(Expanded.Min.Z / CellSize));
		const FIntVector MaxCell(
			FMath::FloorToInt32(Expanded.Max.X / CellSize),
			FMath::FloorToInt32(Expanded.Max.Y / CellSize),
			FMath::FloorToInt32(Expanded.Max.Z / CellSize));
		for (int32 CellX = MinCell.X; CellX <= MaxCell.X; ++CellX)
		{
			for (int32 CellY = MinCell.Y; CellY <= MaxCell.Y; ++CellY)
			{
				for (int32 CellZ = MinCell.Z; CellZ <= MaxCell.Z; ++CellZ)
				{
					Grid.FindOrAdd(FIntVector(CellX, CellY, CellZ)).Add(Index);
				}
			}
		}
	}

	auto HasPointNearTriangles = [AttachmentToleranceCm, ToleranceSquared](
		const FWoodShell& PointShell, const FWoodShell& TriangleShell)
	{
		const int32 TriangleCount = TriangleShell.TriangleVertices.Num() / 3;
		for (int32 TriangleIndex = 0; TriangleIndex < TriangleCount; ++TriangleIndex)
		{
			const FVector3f& A = TriangleShell.TriangleVertices[TriangleIndex * 3];
			const FVector3f& B = TriangleShell.TriangleVertices[TriangleIndex * 3 + 1];
			const FVector3f& C = TriangleShell.TriangleVertices[TriangleIndex * 3 + 2];
			FBox3f TriangleBounds(ForceInit);
			TriangleBounds += A;
			TriangleBounds += B;
			TriangleBounds += C;
			TriangleBounds = TriangleBounds.ExpandBy(AttachmentToleranceCm);
			if (!TriangleBounds.Intersect(PointShell.Bounds))
			{
				continue;
			}
			for (const FVector3f& Point : PointShell.Points)
			{
				if (!TriangleBounds.IsInsideOrOn(Point))
				{
					continue;
				}
				const FVector Closest = FMath::ClosestPointOnTriangleToPoint(
					FVector(Point), FVector(A), FVector(B), FVector(C));
				if (FVector::DistSquared(FVector(Point), Closest) <= ToleranceSquared)
				{
					return true;
				}
			}
		}
		return false;
	};

	auto AreShellsAttached = [&Shells, AttachmentToleranceCm, &HasPointNearTriangles](int32 First, int32 Second)
	{
		if (!Shells[First].Bounds.ExpandBy(AttachmentToleranceCm).Intersect(Shells[Second].Bounds))
		{
			return false;
		}
		return HasPointNearTriangles(Shells[First], Shells[Second]) ||
			HasPointNearTriangles(Shells[Second], Shells[First]);
	};

	TArray<uint8> Attached;
	Attached.Init(0, Shells.Num());
	TArray<int32> Queue;
	constexpr float BaseAnchorMarginCm = 25.0f;
	for (int32 Index = 0; Index < Shells.Num(); ++Index)
	{
		if (Index == TrunkIndex || (Shells[Index].Bounds.IsValid && Shells[Index].Bounds.Min.Z <= BaseZ + BaseAnchorMarginCm))
		{
			Attached[Index] = 1;
			Queue.Add(Index);
		}
	}

	TSet<int32> Candidates;
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const int32 Current = Queue[Head];
		const FBox3f Expanded = Shells[Current].Bounds.ExpandBy(AttachmentToleranceCm);
		const FIntVector MinCell(
			FMath::FloorToInt32(Expanded.Min.X / CellSize),
			FMath::FloorToInt32(Expanded.Min.Y / CellSize),
			FMath::FloorToInt32(Expanded.Min.Z / CellSize));
		const FIntVector MaxCell(
			FMath::FloorToInt32(Expanded.Max.X / CellSize),
			FMath::FloorToInt32(Expanded.Max.Y / CellSize),
			FMath::FloorToInt32(Expanded.Max.Z / CellSize));
		Candidates.Reset();
		for (int32 CellX = MinCell.X; CellX <= MaxCell.X; ++CellX)
		{
			for (int32 CellY = MinCell.Y; CellY <= MaxCell.Y; ++CellY)
			{
				for (int32 CellZ = MinCell.Z; CellZ <= MaxCell.Z; ++CellZ)
				{
					if (const TArray<int32>* Bucket = Grid.Find(FIntVector(CellX, CellY, CellZ)))
					{
						for (const int32 Neighbor : *Bucket)
						{
							if (!Attached[Neighbor])
							{
								Candidates.Add(Neighbor);
							}
						}
					}
				}
			}
		}
		for (const int32 Neighbor : Candidates)
		{
			if (AreShellsAttached(Current, Neighbor))
			{
				Attached[Neighbor] = 1;
				Queue.Add(Neighbor);
			}
		}
	}

	for (int32 Index = 0; Index < Groups.Num(); ++Index)
	{
		if (!Attached[Index])
		{
			OutRemove.Append(Groups[Index]);
		}
	}
}

// Winter shows the timber behind the leaf canopy. Build once from the tree's
// existing wood, so no seasonal LOD ever has to infer branches from a leaf card.
UStaticMesh* UAcHoltburgPreviewLibrary::BuildBareTree(UStaticMesh* Source, int32 Level, bool bUvLeaves, bool bLeafSection, float Thickening, float AttachmentToleranceCm)
{
	FMeshDescription Wood;
	if (!Source || !Source->IsSourceModelValid(Level) || !Source->CloneMeshDescription(Level, Wood))
	{
		return nullptr;
	}
	FStaticMeshAttributes Attributes(Wood);
	const TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	const TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
	TArray<FTriangleID> Remove;
	for (const FTriangleID Face : Wood.Triangles().GetElementIDs())
	{
		if (bLeafSection)
		{
			if (Wood.GetTrianglePolygonGroup(Face).GetValue() != 0)
			{
				Remove.Add(Face);
			}
			continue;
		}
		int32 Leaves = 0;
		for (const FVertexInstanceID Corner : Wood.GetTriangleVertexInstances(Face))
		{
			const FVector2f UV = UVs.Get(Corner, 0);
			const FVector4f Color = Colors[Corner];
			const bool bLeaf = bUvLeaves ? UV.X < 1.5f && UV.Y >= 0.0f && UV.Y <= 1.01f : Color.Y > Color.X;
			Leaves += bLeaf ? 1 : 0;
		}
		if (Leaves >= 2)
		{
			Remove.Add(Face);
		}
	}
	if (Remove.IsEmpty() || Remove.Num() == Wood.Triangles().Num())
	{
		return nullptr;
	}
	Wood.DeleteTriangles(Remove);
	// Retain connected limbs. The twins also have a fringe of detached tassels
	// (short strips as well as single faces) which reads as grass against the sky.
	const bool bTwin = Source->GetName().Contains(TEXT("-twin-"));
	const int32 MinimumFaces = bTwin ? 60 : 2;
	Remove.Reset();
	TSet<FTriangleID> Seen;
	TArray<FTriangleID> Group;
	TArray<TArray<FTriangleID>> KeptGroups;
	TArray<TArray<FTriangleID>> Poles;
	const bool bSmallCrown = Wood.Triangles().Num() == 208;
	for (const FTriangleID Face : Wood.Triangles().GetElementIDs())
	{
		if (Seen.Contains(Face))
		{
			continue;
		}
		Group.Reset();
		Group.Add(Face);
		Seen.Add(Face);
		for (int32 Index = 0; Index < Group.Num(); ++Index)
		{
			for (const FVertexID Vertex : Wood.GetTriangleVertices(Group[Index]))
			{
				for (const FTriangleID Other : Wood.GetVertexConnectedTriangles(Vertex))
				{
					bool bAlreadySeen = false;
					Seen.Add(Other, &bAlreadySeen);
					if (!bAlreadySeen)
					{
						Group.Add(Other);
					}
				}
			}
		}
		if (Group.Num() < MinimumFaces)
		{
			Remove.Append(Group);
		}
		else
		{
			KeptGroups.Add(Group);
		}
	}
	PruneDetachedWinterWood(Wood, KeptGroups, AttachmentToleranceCm, Remove);
	if (bSmallCrown)
	{
		const TSet<FTriangleID> RemovedSet(Remove);
		for (const TArray<FTriangleID>& Kept : KeptGroups)
		{
			if (Kept.Num() == 26 && !RemovedSet.Contains(Kept[0]))
			{
				Poles.Add(Kept);
			}
		}
	}
	Wood.DeleteTriangles(Remove);
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	const TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	for (const FVertexID Vertex : Wood.Vertices().GetElementIDs())
	{
		FVector3f Sum = FVector3f::ZeroVector;
		for (const FVertexInstanceID Corner : Wood.GetVertexVertexInstances(Vertex))
		{
			Sum += Normals[Corner];
		}
		const float Crown = FMath::SmoothStep(0.0f, 250.0f, Positions[Vertex].Z);
		Positions[Vertex] += Sum.GetSafeNormal() * Thickening * Crown;
	}
	for (const TArray<FTriangleID>& Pole : Poles)
	{
		ForkWinterPole(Wood, Pole);
	}
	if (Wood.Triangles().Num() == 0)
	{
		return nullptr;
	}
	if (bTwin)
	{
		ForkWinterTwin(Wood);
	}
	FElementIDRemappings Remap;
	Wood.Compact(Remap);
	const FString Name = TEXT("SM_Bare_") + Source->GetName();
	const FString Path = TEXT("/Game/Mattekar/Rendition/WorldArt/WinterTrees/") + Name;
	UPackage* Package = LoadPackage(nullptr, *Path, LOAD_Quiet | LOAD_NoWarn);
	if (!Package)
	{
		Package = CreatePackage(*Path);
	}
	Package->FullyLoad();
	UStaticMesh* Mesh = NewObject<UStaticMesh>(Package, *Name, RF_Public | RF_Standalone);
	Mesh->GetStaticMaterials() = Source->GetStaticMaterials();
	Mesh->ComplexCollisionMesh = Source;
	Mesh->CreateBodySetup();
	if (Source->GetBodySetup())
	{
		Mesh->GetBodySetup()->CopyBodyPropertiesFrom(Source->GetBodySetup());
	}
	Mesh->SetPositiveBoundsExtension(Source->GetPositiveBoundsExtension());
	Mesh->SetNegativeBoundsExtension(Source->GetNegativeBoundsExtension());
	Mesh->SetNumSourceModels(1);
	FStaticMeshSourceModel& Base = Mesh->GetSourceModel(0);
	Base.BuildSettings = Source->GetSourceModel(Level).BuildSettings;
	Base.BuildSettings.bGenerateLightmapUVs = false;
	Base.BuildSettings.bUseFullPrecisionUVs = true;
	Mesh->CreateMeshDescription(0, MoveTemp(Wood));
	Mesh->CommitMeshDescription(0);
	Mesh->bAutoComputeLODScreenSize = false;
	constexpr float Screens[] = {1.0f, 0.30f, 0.13f, 0.055f};
	constexpr float Fractions[] = {1.0f, 0.60f, 0.32f, 0.16f};
	Mesh->SetNumSourceModels(UE_ARRAY_COUNT(Screens));
	for (int32 Index = 0; Index < Mesh->GetNumSourceModels(); ++Index)
	{
		FStaticMeshSourceModel& Model = Mesh->GetSourceModel(Index);
		Model.ScreenSize.Default = Screens[Index];
		Model.BuildSettings = Mesh->GetSourceModel(0).BuildSettings;
		Model.ReductionSettings.PercentTriangles = bSmallCrown ? FMath::Sqrt(Fractions[Index]) : Fractions[Index];
		Model.ReductionSettings.BaseLODModel = 0;
	}
	Mesh->Build(false);
	Mesh->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Mesh);
	return Mesh;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterTreeBuilderAttachmentTest,
	"Mattekar.Seasons.WinterTreeBuilder.Attachment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterTreeBuilderAttachmentTest::RunTest(const FString&)
{
	FMeshDescription Wood;
	FStaticMeshAttributes Attributes(Wood);
	Attributes.Register();
	const FPolygonGroupID Slot = Wood.CreatePolygonGroup();
	TVertexAttributesRef<FVector3f> Positions = Wood.GetVertexPositions();

	auto AddQuad = [&](const FVector3f& A, const FVector3f& B, const FVector3f& C, const FVector3f& D)
	{
		const FVertexID VA = Wood.CreateVertex();
		const FVertexID VB = Wood.CreateVertex();
		const FVertexID VC = Wood.CreateVertex();
		const FVertexID VD = Wood.CreateVertex();
		Positions[VA] = A;
		Positions[VB] = B;
		Positions[VC] = C;
		Positions[VD] = D;
		const FVertexInstanceID IA = Wood.CreateVertexInstance(VA);
		const FVertexInstanceID IB = Wood.CreateVertexInstance(VB);
		const FVertexInstanceID IC = Wood.CreateVertexInstance(VC);
		const FVertexInstanceID ID = Wood.CreateVertexInstance(VD);
		const FTriangleID First = Wood.CreateTriangle(Slot, {IA, IB, IC});
		const FTriangleID Second = Wood.CreateTriangle(Slot, {IA, IC, ID});
		return TArray<FTriangleID>{First, Second};
	};

	// Trunk (4 faces so it is the largest component, anchored at Z = 0..400).
	TArray<FTriangleID> Trunk = AddQuad(
		FVector3f(-10.0f, 0.0f, 0.0f), FVector3f(10.0f, 0.0f, 0.0f),
		FVector3f(10.0f, 0.0f, 400.0f), FVector3f(-10.0f, 0.0f, 400.0f));
	Trunk.Append(AddQuad(
		FVector3f(10.0f, 0.0f, 0.0f), FVector3f(10.0f, 20.0f, 0.0f),
		FVector3f(10.0f, 20.0f, 400.0f), FVector3f(10.0f, 0.0f, 400.0f)));

	// Primary limb meeting the trunk mid-face at Z = 200 (far from trunk vertices at Z = 0 and 400).
	const TArray<FTriangleID> Limb = AddQuad(
		FVector3f(12.0f, 10.0f, 198.0f), FVector3f(12.0f, 10.0f, 202.0f),
		FVector3f(120.0f, 10.0f, 260.0f), FVector3f(120.0f, 10.0f, 256.0f));

	// Secondary twig attached near the primary limb's outer end.
	const TArray<FTriangleID> Twig = AddQuad(
		FVector3f(118.0f, 10.0f, 262.0f), FVector3f(122.0f, 10.0f, 262.0f),
		FVector3f(160.0f, 10.0f, 300.0f), FVector3f(156.0f, 10.0f, 300.0f));

	// Detached floating branch 40 cm away from all attached wood.
	const TArray<FTriangleID> Floating = AddQuad(
		FVector3f(200.0f, 10.0f, 340.0f), FVector3f(204.0f, 10.0f, 340.0f),
		FVector3f(260.0f, 10.0f, 380.0f), FVector3f(256.0f, 10.0f, 380.0f));

	const TArray<TArray<FTriangleID>> Groups = {Trunk, Limb, Twig, Floating};
	TArray<FTriangleID> Removed;
	PruneDetachedWinterWood(Wood, Groups, 8.0f, Removed);

	TestEqual(TEXT("only the detached branch triangles are pruned"), Removed.Num(), Floating.Num());
	TestTrue(TEXT("first floating triangle is pruned"), Removed.Contains(Floating[0]));
	TestTrue(TEXT("second floating triangle is pruned"), Removed.Contains(Floating[1]));
	TestFalse(TEXT("trunk is kept"), Removed.Contains(Trunk[0]));
	TestFalse(TEXT("mid-face attached limb is kept"), Removed.Contains(Limb[0]));
	TestFalse(TEXT("chained secondary twig is kept"), Removed.Contains(Twig[0]));

	// Zero tolerance disables pruning (used for shader-seated orchard twigs).
	TArray<FTriangleID> DisabledRemoved;
	PruneDetachedWinterWood(Wood, Groups, 0.0f, DisabledRemoved);
	TestEqual(TEXT("zero tolerance keeps all groups"), DisabledRemoved.Num(), 0);
	return true;
}
#endif
