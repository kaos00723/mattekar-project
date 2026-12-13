#include "AcHoltburgPreviewLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "Math/RandomStream.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "PhysicsEngine/BodySetup.h"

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

// Winter shows the timber behind the leaf canopy. Build once from the tree's
// existing wood, so no seasonal LOD ever has to infer branches from a leaf card.
UStaticMesh* UAcHoltburgPreviewLibrary::BuildBareTree(UStaticMesh* Source, int32 Level, bool bUvLeaves, bool bLeafSection, float Thickening)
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
		else if (bSmallCrown && Group.Num() == 26)
		{
			Poles.Add(Group);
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
