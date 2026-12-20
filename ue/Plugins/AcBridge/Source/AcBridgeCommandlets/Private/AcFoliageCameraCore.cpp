#include "AcFoliageCameraCore.h"

#include "AcFoliageCanopy.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"

// Horizontal cross-sections sampled over the mesh's height.
static constexpr int32 SliceCount = 32;
// Trunks start low: a chain begins only in the lowest quarter of the slices.
static constexpr int32 SeedSlices = SliceCount / 4;
// A section is solid when its enclosed area fills this share of the circle its farthest point spans:
// a trunk ring is close to 1, a cluster of crossing cards encloses almost nothing.
static constexpr double SolidFill = 0.3;
// Loops stacked into one hull; a leaning or flaring trunk follows its slices hull by hull.
static constexpr int32 LoopsPerHull = 4;
// Points kept around each loop: the farthest point in each angular bin.
static constexpr int32 OutlineBins = 16;
// A few trees in one mesh (a fir row) stay well under this; it only bounds a pathological mesh.
static constexpr int32 MaxElements = 24;

namespace
{
	// A cross-section edge, by the mesh edge it lies on. UV seams split vertices but not positions, so
	// the two triangles across a seam meet on the same key and their segments join one loop.
	struct FEdgeKey
	{
		FIntVector A{0, 0, 0};
		FIntVector B{0, 0, 0};

		bool operator==(const FEdgeKey& Other) const { return A == Other.A && B == Other.B; }
		friend uint32 GetTypeHash(const FEdgeKey& Key) { return HashCombine(GetTypeHash(Key.A), GetTypeHash(Key.B)); }
	};

	struct FCrossSection
	{
		double Z = 0.0;
		FVector2D Center{FVector2D::ZeroVector};
		double Radius = 0.0;
		TArray<FVector2D> Outline;
	};

	struct FTrunkChain
	{
		TArray<const FCrossSection*> Sections;
		double BaseRadius = 0.0;
		bool bFromBase = false;
	};
}

static FIntVector QuantizePosition(const FVector3f& Position)
{
	return FIntVector(FMath::RoundToInt32(Position.X * 64.0f), FMath::RoundToInt32(Position.Y * 64.0f),
		FMath::RoundToInt32(Position.Z * 64.0f));
}

static FEdgeKey MakeEdgeKey(const FVector3f& First, const FVector3f& Second)
{
	FIntVector A = QuantizePosition(First);
	FIntVector B = QuantizePosition(Second);
	if (B.X < A.X || (B.X == A.X && (B.Y < A.Y || (B.Y == A.Y && B.Z < A.Z))))
	{
		Swap(A, B);
	}
	return FEdgeKey{A, B};
}

static int32 FindRoot(TArray<int32>& Parent, int32 Index)
{
	while (Parent[Index] != Index)
	{
		Parent[Index] = Parent[Parent[Index]];
		Index = Parent[Index];
	}
	return Index;
}

// The solid loops where the plane at Z cuts the mesh. Each triangle crossing the plane gives a segment,
// oriented by the triangle's facing; segments sharing a mesh edge join one group, and a group's signed
// area (the shoelace sum over its oriented segments) is the area it encloses when it closes.
static TArray<FCrossSection> CutSolidSections(TConstArrayView<FVector3f> Positions, TConstArrayView<uint32> Indices,
	TConstArrayView<int32> Crossing, double Z)
{
	struct FSegment
	{
		FVector2D From{FVector2D::ZeroVector};
		FVector2D To{FVector2D::ZeroVector};
		int32 Edge = INDEX_NONE;
	};
	TMap<FEdgeKey, int32> EdgeIds;
	TArray<int32> Parent;
	TArray<FSegment> Segments;
	const auto EdgeId = [&EdgeIds, &Parent](const FEdgeKey& Key)
	{
		if (const int32* Found = EdgeIds.Find(Key))
		{
			return *Found;
		}
		const int32 Id = Parent.Add(Parent.Num());
		EdgeIds.Add(Key, Id);
		return Id;
	};
	for (const int32 Triangle : Crossing)
	{
		const FVector3f Corner[3] = {Positions[Indices[Triangle * 3]], Positions[Indices[Triangle * 3 + 1]],
			Positions[Indices[Triangle * 3 + 2]]};
		FVector2D Points[2];
		int32 Edges[2] = {INDEX_NONE, INDEX_NONE};
		int32 Count = 0;
		for (int32 Side = 0; Side < 3 && Count < 2; ++Side)
		{
			const FVector3f& P = Corner[Side];
			const FVector3f& Q = Corner[(Side + 1) % 3];
			if ((P.Z - Z) * (Q.Z - Z) >= 0.0)
			{
				continue;
			}
			const double T = (Z - P.Z) / (Q.Z - P.Z);
			Points[Count] = FVector2D(P.X + (Q.X - P.X) * T, P.Y + (Q.Y - P.Y) * T);
			Edges[Count] = EdgeId(MakeEdgeKey(P, Q));
			++Count;
		}
		if (Count != 2)
		{
			continue;
		}
		const FVector3f Normal = FVector3f::CrossProduct(Corner[1] - Corner[0], Corner[2] - Corner[0]);
		const FVector2D Facing(-Normal.Y, Normal.X);
		if (FVector2D::DotProduct(Points[1] - Points[0], Facing) < 0.0)
		{
			Swap(Points[0], Points[1]);
		}
		Parent[FindRoot(Parent, Edges[0])] = FindRoot(Parent, Edges[1]);
		Segments.Add(FSegment{Points[0], Points[1], Edges[0]});
	}

	TMap<int32, TArray<int32>> Groups;
	for (int32 Index = 0; Index < Segments.Num(); ++Index)
	{
		Groups.FindOrAdd(FindRoot(Parent, Segments[Index].Edge)).Add(Index);
	}
	TArray<FCrossSection> Solid;
	for (const TPair<int32, TArray<int32>>& Group : Groups)
	{
		FVector2D Center = FVector2D::ZeroVector;
		for (const int32 Index : Group.Value)
		{
			Center += Segments[Index].From + Segments[Index].To;
		}
		Center /= 2.0 * Group.Value.Num();
		double Area = 0.0;
		double Reach = 0.0;
		for (const int32 Index : Group.Value)
		{
			const FVector2D From = Segments[Index].From - Center;
			const FVector2D To = Segments[Index].To - Center;
			Area += 0.5 * FVector2D::CrossProduct(From, To);
			Reach = FMath::Max(Reach, FMath::Max(From.Size(), To.Size()));
		}
		Area = FMath::Abs(Area);
		const double Radius = FMath::Sqrt(Area / UE_DOUBLE_PI);
		if (Area <= SolidFill * UE_DOUBLE_PI * Reach * Reach || Radius < AcFoliageCameraCore::MinTrunkRadius)
		{
			continue;
		}
		FCrossSection& Section = Solid.AddDefaulted_GetRef();
		Section.Z = Z;
		Section.Center = Center;
		Section.Radius = Radius;
		TArray<double> Farthest;
		Farthest.Init(-1.0, OutlineBins);
		TArray<FVector2D> Outline;
		Outline.Init(Center, OutlineBins);
		for (const int32 Index : Group.Value)
		{
			for (const FVector2D& Point : {Segments[Index].From, Segments[Index].To})
			{
				const FVector2D Offset = Point - Center;
				const double Angle = FMath::Atan2(Offset.Y, Offset.X) + UE_DOUBLE_PI;
				const int32 Bin = FMath::Clamp(FMath::FloorToInt32(Angle / UE_DOUBLE_TWO_PI * OutlineBins), 0, OutlineBins - 1);
				if (Offset.SizeSquared() > Farthest[Bin])
				{
					Farthest[Bin] = Offset.SizeSquared();
					Outline[Bin] = Point;
				}
			}
		}
		for (int32 Bin = 0; Bin < OutlineBins; ++Bin)
		{
			if (Farthest[Bin] >= 0.0)
			{
				Section.Outline.Add(Outline[Bin]);
			}
		}
	}
	return Solid;
}

// Stacks solid sections into trunk chains from the base up. A chain continues into the nearest section
// above that stays about as thick: a crown blob that swallows it, or a limb thinner than a quarter of the
// trunk's base, ends it. A second section above at least half as thick is a fork and starts its own chain.
static TArray<FTrunkChain> StackChains(const TArray<TArray<FCrossSection>>& Slices)
{
	TArray<FTrunkChain> Chains;
	TArray<int32> Active;
	for (int32 SliceIndex = 0; SliceIndex < Slices.Num(); ++SliceIndex)
	{
		const TArray<FCrossSection>& Sections = Slices[SliceIndex];
		TArray<bool> Used;
		Used.Init(false, Sections.Num());
		TArray<int32> Next;
		for (const int32 ChainIndex : Active)
		{
			const FCrossSection& Last = *Chains[ChainIndex].Sections.Last();
			const double BaseRadius = Chains[ChainIndex].BaseRadius;
			TArray<int32> Above;
			for (int32 Index = 0; Index < Sections.Num(); ++Index)
			{
				const FCrossSection& Section = Sections[Index];
				if (!Used[Index] &&
					FVector2D::Distance(Section.Center, Last.Center) <= 1.5 * FMath::Max(Last.Radius, Section.Radius) &&
					Section.Radius <= 2.0 * Last.Radius && Section.Radius >= 0.25 * BaseRadius)
				{
					Above.Add(Index);
				}
			}
			Above.Sort([&Sections](int32 Left, int32 Right) { return Sections[Left].Radius > Sections[Right].Radius; });
			for (int32 Rank = 0; Rank < Above.Num(); ++Rank)
			{
				const FCrossSection& Section = Sections[Above[Rank]];
				if (Rank > 0 && Section.Radius < 0.5 * Last.Radius)
				{
					continue;
				}
				Used[Above[Rank]] = true;
				if (Rank == 0)
				{
					Chains[ChainIndex].Sections.Add(&Section);
					Next.Add(ChainIndex);
				}
				else
				{
					FTrunkChain Fork;
					Fork.Sections = {&Last, &Section};
					Fork.BaseRadius = BaseRadius;
					Next.Add(Chains.Add(MoveTemp(Fork)));
				}
			}
		}
		if (SliceIndex < SeedSlices)
		{
			for (int32 Index = 0; Index < Sections.Num(); ++Index)
			{
				if (!Used[Index])
				{
					FTrunkChain Seed;
					Seed.Sections = {&Sections[Index]};
					Seed.BaseRadius = Sections[Index].Radius;
					Seed.bFromBase = true;
					Next.Add(Chains.Add(MoveTemp(Seed)));
				}
			}
		}
		Active = MoveTemp(Next);
	}
	return Chains;
}

bool AcFoliageCameraCore::IsFoliageMaterial(const UMaterialInterface* Material)
{
	// Every Remastered tree, palm, fir, fern and shrub shades its foliage so. Two-sided masked alone is not
	// enough: doors, reed window shades and hung town dressing are cut out that way too.
	return Material && Material->GetShadingModels().HasShadingModel(MSM_TwoSidedFoliage);
}

bool AcFoliageCameraCore::IsFoliageMesh(const UStaticMesh& Mesh)
{
	// Any slot, drawn or not: a tree with modelled branches draws more bark than leaves, and its winter
	// build keeps the leaf slot while drawing bark alone.
	for (const FStaticMaterial& Slot : Mesh.GetStaticMaterials())
	{
		if (IsFoliageMaterial(Slot.MaterialInterface))
		{
			return true;
		}
	}
	return false;
}

bool AcFoliageCameraCore::HasAuthoredCore(const UBodySetup& BodySetup)
{
	if (BodySetup.CollisionTraceFlag != CTF_UseSimpleAsComplex)
	{
		return false;
	}
	for (int32 Index = 0; Index < BodySetup.AggGeom.GetElementCount(); ++Index)
	{
		const FKShapeElem* Element = BodySetup.AggGeom.GetElement(Index);
		if (Element && Element->GetName() != FName(DerivedElementName))
		{
			return true;
		}
	}
	return false;
}

TArray<FKConvexElem> AcFoliageCameraCore::DeriveTrunkCore(TConstArrayView<FVector3f> Positions,
	TConstArrayView<uint32> Indices)
{
	TArray<FKConvexElem> Core;
	const int32 TriangleCount = Indices.Num() / 3;
	if (TriangleCount == 0)
	{
		return Core;
	}
	float MinZ = TNumericLimits<float>::Max();
	float MaxZ = TNumericLimits<float>::Lowest();
	for (const uint32 Index : Indices)
	{
		if (!Positions.IsValidIndex(Index))
		{
			return Core;
		}
		MinZ = FMath::Min(MinZ, Positions[Index].Z);
		MaxZ = FMath::Max(MaxZ, Positions[Index].Z);
	}
	const double Height = MaxZ - MinZ;
	if (Height <= UE_KINDA_SMALL_NUMBER)
	{
		return Core;
	}

	// Bucket triangles by the slices they span, so each cut tests only its own triangles.
	TArray<TArray<int32>> Crossing;
	Crossing.SetNum(SliceCount);
	for (int32 Triangle = 0; Triangle < TriangleCount; ++Triangle)
	{
		const float A = Positions[Indices[Triangle * 3]].Z;
		const float B = Positions[Indices[Triangle * 3 + 1]].Z;
		const float C = Positions[Indices[Triangle * 3 + 2]].Z;
		const double Low = (FMath::Min3(A, B, C) - MinZ) / Height * SliceCount - 0.5;
		const double High = (FMath::Max3(A, B, C) - MinZ) / Height * SliceCount - 0.5;
		for (int32 Slice = FMath::Max(0, FMath::CeilToInt32(Low)); Slice <= FMath::Min(SliceCount - 1, FMath::FloorToInt32(High)); ++Slice)
		{
			Crossing[Slice].Add(Triangle);
		}
	}
	TArray<TArray<FCrossSection>> Slices;
	Slices.SetNum(SliceCount);
	for (int32 Slice = 0; Slice < SliceCount; ++Slice)
	{
		const double Z = MinZ + Height * (Slice + 0.5) / SliceCount;
		Slices[Slice] = CutSolidSections(Positions, Indices, Crossing[Slice], Z);
	}

	for (const FTrunkChain& Chain : StackChains(Slices))
	{
		for (int32 Start = 0; Start + 1 < Chain.Sections.Num(); Start += LoopsPerHull)
		{
			FKConvexElem& Hull = Core.AddDefaulted_GetRef();
			Hull.SetName(FName(DerivedElementName));
			const int32 End = FMath::Min(Start + LoopsPerHull, Chain.Sections.Num() - 1);
			for (int32 Index = Start; Index <= End; ++Index)
			{
				for (const FVector2D& Point : Chain.Sections[Index]->Outline)
				{
					Hull.VertexData.Add(FVector(Point.X, Point.Y, Chain.Sections[Index]->Z));
				}
			}
			// A trunk from the base reaches down to the mesh's foot, under the lowest slice.
			if (Start == 0 && Chain.bFromBase)
			{
				for (const FVector2D& Point : Chain.Sections[0]->Outline)
				{
					Hull.VertexData.Add(FVector(Point.X, Point.Y, MinZ));
				}
			}
			Hull.UpdateElemBox();
		}
	}
	if (Core.Num() > MaxElements)
	{
		Core.Sort([](const FKConvexElem& Left, const FKConvexElem& Right)
		{
			return Left.ElemBox.GetVolume() > Right.ElemBox.GetVolume();
		});
		Core.SetNum(MaxElements);
	}
	return Core;
}

static bool SameCore(const FKAggregateGeom& Current, const TArray<FKConvexElem>& Core)
{
	if (Current.GetElementCount() != Core.Num() || Current.ConvexElems.Num() != Core.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < Core.Num(); ++Index)
	{
		if (Current.ConvexElems[Index].VertexData != Core[Index].VertexData)
		{
			return false;
		}
	}
	return true;
}

const UAcFoliageCanopy* AcFoliageCameraCore::FindCanopy(const UStaticMesh& Mesh)
{
	if (const TArray<UAssetUserData*>* UserData = Mesh.GetAssetUserDataArray())
	{
		for (const UAssetUserData* Data : *UserData)
		{
			if (const UAcFoliageCanopy* Canopy = Cast<UAcFoliageCanopy>(Data))
			{
				return Canopy;
			}
		}
	}
	return nullptr;
}

// The canopy is the leaves weather sees: the triangles of the mesh's foliage-shaded sections.
static bool ApplyCanopy(UStaticMesh& Mesh, const FStaticMeshLODResources& Lod, TConstArrayView<FVector3f> Positions,
	TConstArrayView<uint32> Indices)
{
	const TArray<FStaticMaterial>& Materials = Mesh.GetStaticMaterials();
	TArray<uint32> FoliageIndices;
	for (const FStaticMeshSection& Section : Lod.Sections)
	{
		if (!Materials.IsValidIndex(Section.MaterialIndex) ||
			!AcFoliageCameraCore::IsFoliageMaterial(Materials[Section.MaterialIndex].MaterialInterface))
		{
			continue;
		}
		const int32 First = static_cast<int32>(Section.FirstIndex);
		const int32 Count = static_cast<int32>(Section.NumTriangles) * 3;
		if (First >= 0 && First + Count <= Indices.Num())
		{
			FoliageIndices.Append(Indices.Slice(First, Count));
		}
	}
	UAcFoliageCanopy* Canopy = NewObject<UAcFoliageCanopy>(&Mesh);
	Canopy->Build(Positions, FoliageIndices);
	const UAcFoliageCanopy* Current = AcFoliageCameraCore::FindCanopy(Mesh);
	if (Current && Current->IsSameAs(*Canopy))
	{
		Canopy->MarkAsGarbage();
		return false;
	}
	Mesh.RemoveUserDataOfClass(UAcFoliageCanopy::StaticClass());
	Mesh.AddAssetUserData(Canopy);
	return true;
}

bool AcFoliageCameraCore::ApplyFoliageCollision(UStaticMesh& Mesh)
{
	if (!IsFoliageMesh(Mesh))
	{
		return false;
	}
	const FStaticMeshRenderData* RenderData = Mesh.GetRenderData();
	if (!RenderData || RenderData->LODResources.IsEmpty())
	{
		return false;
	}
	const FStaticMeshLODResources& Lod = RenderData->LODResources[0];
	const FPositionVertexBuffer& PositionBuffer = Lod.VertexBuffers.PositionVertexBuffer;
	TArray<FVector3f> Positions;
	Positions.Reserve(PositionBuffer.GetNumVertices());
	for (uint32 Vertex = 0; Vertex < PositionBuffer.GetNumVertices(); ++Vertex)
	{
		Positions.Add(PositionBuffer.VertexPosition(Vertex));
	}
	TArray<uint32> Indices;
	Lod.IndexBuffer.GetCopy(Indices);
	const bool bCanopyChanged = ApplyCanopy(Mesh, Lod, Positions, Indices);

	if (!Mesh.GetBodySetup())
	{
		Mesh.CreateBodySetup();
	}
	UBodySetup* BodySetup = Mesh.GetBodySetup();
	if (!BodySetup || HasAuthoredCore(*BodySetup))
	{
		return bCanopyChanged;
	}
	TArray<FKConvexElem> Core = DeriveTrunkCore(Positions, Indices);
	if (BodySetup->CollisionTraceFlag == CTF_UseSimpleAsComplex && SameCore(BodySetup->AggGeom, Core))
	{
		return bCanopyChanged;
	}
	BodySetup->AggGeom.EmptyElements();
	BodySetup->AggGeom.ConvexElems = MoveTemp(Core);
	BodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	BodySetup->bNeverNeedsCookedCollisionData = false;
	BodySetup->InvalidatePhysicsData();
	BodySetup->CreatePhysicsMeshes();
	return true;
}
