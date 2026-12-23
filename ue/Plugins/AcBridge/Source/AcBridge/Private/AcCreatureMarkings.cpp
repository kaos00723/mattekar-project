#include "AcCreatureMarkings.h"
#include "AcRuntimeSkeletalAssembly.h"
#include "Algo/Sort.h"
#include "Async/ParallelFor.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "Math/Box.h"
#include "Templates/Atomic.h"

// Grown covered texels around each chart, so a bilinear sample at a chart's edge reads paint.
static constexpr int32 MarkingDilateTexels = 3;
// Retail clip-map key indices draw transparent.
static constexpr uint16 MarkingClipIndexLimit = 8;

static FVector2f AcMarkingTexel(const FVector2f& Uv, int32 Size)
{
	// Texel centres sit at integer coordinates after the half-texel shift.
	return Uv * static_cast<float>(Size) - FVector2f(0.5f, 0.5f);
}

namespace
{
	/**
	 * The Local triangles one part may take its paint from, in a bounding volume tree: FindNearest gives exactly what a
	 * scan over them in order does (the first of the nearest), without testing them all for every texel (#9356).
	 */
	class FAcMarkingTriangleTree
	{
	public:
		FAcMarkingTriangleTree(TConstArrayView<FAcMarkingTriangle> InLocal, TArray<int32>&& Candidates);
		/** The nearest triangle's index in Local, or INDEX_NONE. Near is a triangle of this tree likely to be close (the last
		 *  answer), or INDEX_NONE: it only saves work. */
		int32 FindNearest(const FVector& Point, int32 Near, FVector& OutClosest) const;

	private:
		struct FNode
		{
			FVector3f Min{FVector3f::ZeroVector};
			FVector3f Max{FVector3f::ZeroVector};
			/** A leaf's triangles in Order, or an inner node's children: First and First + 1, with Count 0. */
			int32 First = 0;
			int32 Count = 0;
		};
		struct FBest
		{
			double Distance = TNumericLimits<double>::Max();
			int32 Index = INDEX_NONE;
			FVector Closest = FVector::ZeroVector;
		};
		static constexpr int32 LeafTriangles = 4;
		static double DistanceSquared(const FNode& Node, const FVector& Point);
		void Split(int32 NodeIndex, int32 First, int32 Count);
		void Test(int32 Index, const FVector& Point, FBest& Best) const;

		TConstArrayView<FAcMarkingTriangle> Local;
		/** Triangles too thin for the closest-point test to be trusted near its own bounds: always tested. */
		TArray<int32> Thin;
		TArray<int32> Order;
		TArray<FNode> Nodes;
	};
}

FAcMarkingTriangleTree::FAcMarkingTriangleTree(TConstArrayView<FAcMarkingTriangle> InLocal, TArray<int32>&& Candidates)
	: Local(InLocal)
{
	Order.Reserve(Candidates.Num());
	for (const int32 Index : Candidates)
	{
		// The engine's test gives a triangle whose normal is too short to normalize (1e-8 squared) the point itself, at no
		// distance, wherever the point is. The scan let such a triangle win, so no box may leave it out.
		const FAcMarkingTriangle& Triangle = Local[Index];
		const FVector A(Triangle.A);
		const double NormalSquared = FVector::CrossProduct(FVector(Triangle.B) - A, FVector(Triangle.C) - A).SizeSquared();
		const bool bSound = NormalSquared >= 1e-6 && FMath::IsFinite(NormalSquared);
		(bSound ? Order : Thin).Add(Index);
	}
	if (!Order.IsEmpty())
	{
		Nodes.Reserve(Order.Num());
		Nodes.AddDefaulted();
		Split(0, 0, Order.Num());
	}
}

void FAcMarkingTriangleTree::Split(int32 NodeIndex, int32 First, int32 Count)
{
	FBox3f Box(ForceInit);
	FBox3f Centres(ForceInit);
	const auto Centre = [this](int32 Index) { return (Local[Index].A + Local[Index].B + Local[Index].C) / 3.0f; };
	for (const int32 Index : MakeArrayView(Order).Slice(First, Count))
	{
		Box += Local[Index].A;
		Box += Local[Index].B;
		Box += Local[Index].C;
		Centres += Centre(Index);
	}
	// Room for the closest-point test's rounding, so a box is never farther than a point the test returns inside it.
	const FVector3f Padding(1e-3f + 1e-5f * FMath::Max(Box.Min.GetAbsMax(), Box.Max.GetAbsMax()));
	Nodes[NodeIndex].Min = Box.Min - Padding;
	Nodes[NodeIndex].Max = Box.Max + Padding;
	if (Count <= LeafTriangles)
	{
		Nodes[NodeIndex].First = First;
		Nodes[NodeIndex].Count = Count;
		return;
	}
	const FVector3f Extent = Centres.Max - Centres.Min;
	const int32 Axis = Extent.X >= Extent.Y && Extent.X >= Extent.Z ? 0 : Extent.Y >= Extent.Z ? 1 : 2;
	Algo::SortBy(MakeArrayView(Order).Slice(First, Count), [&Centre, Axis](int32 Index) { return Centre(Index)[Axis]; });
	const int32 Children = Nodes.AddDefaulted(2);
	Nodes[NodeIndex].First = Children;
	const int32 Half = Count / 2;
	Split(Children, First, Half);
	Split(Children + 1, First + Half, Count - Half);
}

double FAcMarkingTriangleTree::DistanceSquared(const FNode& Node, const FVector& Point)
{
	const FVector Clamped(FMath::Clamp<double>(Point.X, Node.Min.X, Node.Max.X),
		FMath::Clamp<double>(Point.Y, Node.Min.Y, Node.Max.Y), FMath::Clamp<double>(Point.Z, Node.Min.Z, Node.Max.Z));
	return FVector::DistSquared(Clamped, Point);
}

void FAcMarkingTriangleTree::Test(int32 Index, const FVector& Point, FBest& Best) const
{
	const FAcMarkingTriangle& Triangle = Local[Index];
	const FVector Candidate = FMath::ClosestPointOnTriangleToPoint(Point, FVector(Triangle.A), FVector(Triangle.B),
		FVector(Triangle.C));
	const double Distance = FVector::DistSquared(Candidate, Point);
	// Triangles that share an edge tie along it: the first in Local's order wins, whatever order the tree reaches them in.
	if (Distance < Best.Distance || (Distance == Best.Distance && Index < Best.Index))
	{
		Best.Distance = Distance;
		Best.Index = Index;
		Best.Closest = Candidate;
	}
}

int32 FAcMarkingTriangleTree::FindNearest(const FVector& Point, int32 Near, FVector& OutClosest) const
{
	FBest Best;
	if (Near != INDEX_NONE)
	{
		Test(Near, Point, Best);
	}
	for (const int32 Index : Thin)
	{
		Test(Index, Point, Best);
	}
	TArray<TPair<int32, double>, TInlineAllocator<64>> Open;
	if (!Nodes.IsEmpty())
	{
		Open.Emplace(0, DistanceSquared(Nodes[0], Point));
	}
	while (!Open.IsEmpty())
	{
		const TPair<int32, double> Next = Open.Pop(EAllowShrinking::No);
		// A box exactly as far as the best may still hold an earlier triangle that ties with it.
		if (Next.Value > Best.Distance)
		{
			continue;
		}
		const FNode& Node = Nodes[Next.Key];
		if (Node.Count > 0)
		{
			for (const int32 Index : MakeArrayView(Order).Slice(Node.First, Node.Count))
			{
				Test(Index, Point, Best);
			}
			continue;
		}
		TPair<int32, double> Closer(Node.First, DistanceSquared(Nodes[Node.First], Point));
		TPair<int32, double> Farther(Node.First + 1, DistanceSquared(Nodes[Node.First + 1], Point));
		if (Farther.Value < Closer.Value)
		{
			Swap(Closer, Farther);
		}
		Open.Add(Farther);
		Open.Add(Closer);
	}
	OutClosest = Best.Closest;
	return Best.Index;
}

FAcCreatureMarkingMap AcBuildCreatureMarkingMap(TConstArrayView<FAcMarkingTriangle> Authored,
	TConstArrayView<FAcMarkingTriangle> Local, int32 Size, const TMap<int32, float>& PartShifts)
{
	FAcCreatureMarkingMap Map;
	if (Size <= 0 || Authored.IsEmpty() || Local.IsEmpty())
	{
		return Map;
	}
	const int32 Texels = Size * Size;
	// Each texel's point on the authored surface and the part it rides, rasterized from the UVs.
	TArray<FVector3f> Points;
	Points.SetNumUninitialized(Texels);
	TArray<int32> Parts;
	Parts.Init(INDEX_NONE, Texels);
	TBitArray<> Covered(false, Texels);
	for (const FAcMarkingTriangle& Triangle : Authored)
	{
		const FVector2f A = AcMarkingTexel(Triangle.UvA, Size);
		const FVector2f B = AcMarkingTexel(Triangle.UvB, Size);
		const FVector2f C = AcMarkingTexel(Triangle.UvC, Size);
		const float Area = (B.Y - C.Y) * (A.X - C.X) + (C.X - B.X) * (A.Y - C.Y);
		if (FMath::Abs(Area) < 1e-12f)
		{
			continue;
		}
		const int32 X0 = FMath::Max(FMath::FloorToInt32(FMath::Min3(A.X, B.X, C.X)), 0);
		const int32 Y0 = FMath::Max(FMath::FloorToInt32(FMath::Min3(A.Y, B.Y, C.Y)), 0);
		const int32 X1 = FMath::Min(FMath::CeilToInt32(FMath::Max3(A.X, B.X, C.X)), Size - 1);
		const int32 Y1 = FMath::Min(FMath::CeilToInt32(FMath::Max3(A.Y, B.Y, C.Y)), Size - 1);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const float WeightA = ((B.Y - C.Y) * (X - C.X) + (C.X - B.X) * (Y - C.Y)) / Area;
				const float WeightB = ((C.Y - A.Y) * (X - C.X) + (A.X - C.X) * (Y - C.Y)) / Area;
				const float WeightC = 1.0f - WeightA - WeightB;
				if (WeightA < -1e-6f || WeightB < -1e-6f || WeightC < -1e-6f)
				{
					continue;
				}
				const int32 Texel = Y * Size + X;
				Points[Texel] = Triangle.A * WeightA + Triangle.B * WeightB + Triangle.C * WeightC;
				Parts[Texel] = Triangle.Part;
				Covered[Texel] = true;
			}
		}
	}
	// The Local triangles each part may take its paint from; a part with none takes any.
	TMap<int32, TArray<int32>> PartTriangles;
	TArray<int32> AllTriangles;
	for (int32 Index = 0; Index < Local.Num(); ++Index)
	{
		PartTriangles.FindOrAdd(Local[Index].Part).Add(Index);
		AllTriangles.Add(Index);
	}
	TMap<int32, FAcMarkingTriangleTree> PartTrees;
	for (TPair<int32, TArray<int32>>& Entry : PartTriangles)
	{
		PartTrees.Emplace(Entry.Key, FAcMarkingTriangleTree(Local, MoveTemp(Entry.Value)));
	}
	const FAcMarkingTriangleTree AllTree(Local, MoveTemp(AllTriangles));
	// Texels project from where they stand: the fit already seats each authored part on its Local one, so the
	// eyes sit at retail's eye height and the band under them lands there. Remapping a part's heights (by its
	// box or silhouette) misplaces a face whose snout and brow differ from retail's around the same eyes. Where
	// the authored features do sit off retail's heights, the payload's shift for the part says by how much.
	Map.Size = Size;
	Map.Slots.Init(INDEX_NONE, Texels);
	Map.Uvs.Init(FVector2f::ZeroVector, Texels);
	// In the background: at normal priority the rows held every worker, and the renderer waited for them (#9356).
	ParallelFor(TEXT("AcCreatureMarkingMap"), Size, 1, [&](int32 Row)
	{
		const FAcMarkingTriangleTree* LastTree = nullptr;
		int32 LastNearest = INDEX_NONE;
		for (int32 Texel = Row * Size; Texel < (Row + 1) * Size; ++Texel)
		{
			if (!Covered[Texel])
			{
				continue;
			}
			const FAcMarkingTriangleTree* PartTree = PartTrees.Find(Parts[Texel]);
			const FAcMarkingTriangleTree* Tree = PartTree ? PartTree : &AllTree;
			const float* Shift = PartShifts.Find(Parts[Texel]);
			const FVector Point(Points[Texel] + FVector3f(0.0f, 0.0f, Shift ? *Shift : 0.0f));
			FVector Closest = FVector::ZeroVector;
			const int32 Nearest = Tree->FindNearest(Point, Tree == LastTree ? LastNearest : INDEX_NONE, Closest);
			LastTree = Tree;
			LastNearest = Nearest;
			if (Nearest == INDEX_NONE || Local[Nearest].Slot < 0 || Local[Nearest].Slot > MAX_int16)
			{
				continue;
			}
			const FAcMarkingTriangle& Triangle = Local[Nearest];
			const FVector Weights = FMath::ComputeBaryCentric2D(Closest, FVector(Triangle.A), FVector(Triangle.B),
				FVector(Triangle.C));
			Map.Slots[Texel] = static_cast<int16>(Triangle.Slot);
			Map.Uvs[Texel] = Triangle.UvA * static_cast<float>(Weights.X) + Triangle.UvB * static_cast<float>(Weights.Y) +
				Triangle.UvC * static_cast<float>(Weights.Z);
		}
	}, EParallelForFlags::BackgroundPriority);
	for (int32 Pass = 0; Pass < MarkingDilateTexels; ++Pass)
	{
		const TArray<int16> Slots = Map.Slots;
		const TArray<FVector2f> Uvs = Map.Uvs;
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const int32 Texel = Y * Size + X;
				if (Slots[Texel] != INDEX_NONE)
				{
					continue;
				}
				for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)})
				{
					const int32 NeighbourX = X + Step.X;
					const int32 NeighbourY = Y + Step.Y;
					if (NeighbourX < 0 || NeighbourY < 0 || NeighbourX >= Size || NeighbourY >= Size)
					{
						continue;
					}
					const int32 Neighbour = NeighbourY * Size + NeighbourX;
					if (Slots[Neighbour] != INDEX_NONE)
					{
						Map.Slots[Texel] = Slots[Neighbour];
						Map.Uvs[Texel] = Uvs[Neighbour];
						break;
					}
				}
			}
		}
	}
	return Map;
}

bool AcIsCreatureMarkIndex(uint16 Index, bool bClipmap, TConstArrayView<TRange<int32>> Marks)
{
	if (bClipmap && Index < MarkingClipIndexLimit)
	{
		return false;
	}
	return Marks.ContainsByPredicate([Index](const TRange<int32>& Range) { return Range.Contains(Index); });
}

static FLinearColor AcMarkingLinear(uint32 Argb)
{
	return FLinearColor::FromSRGBColor(FColor(static_cast<uint8>(Argb >> 16), static_cast<uint8>(Argb >> 8),
		static_cast<uint8>(Argb)));
}

bool AcComposeCreatureMarkings(const FAcCreatureMarkingMap& Map, TConstArrayView<FAcMarkingSlotPaint> Slots,
	TConstArrayView<TRange<int32>> Marks, float Brightness, TArray<FColor>& OutPixels)
{
	OutPixels.Reset();
	if (Map.IsEmpty() || Marks.IsEmpty())
	{
		return false;
	}
	const int32 Size = Map.Size;
	OutPixels.Init(FColor(0, 0, 0, 0), Size * Size);
	TAtomic<bool> bMarked(false);
	ParallelFor(TEXT("AcCreatureMarkingOverlay"), Size, 1, [&](int32 Row)
	{
		for (int32 Texel = Row * Size; Texel < (Row + 1) * Size; ++Texel)
		{
			const int32 Slot = Map.Slots[Texel];
			if (!Slots.IsValidIndex(Slot) || !Slots[Slot].Map || Slots[Slot].Colors.IsEmpty())
			{
				continue;
			}
			const FAcMarkingSlotPaint& Paint = Slots[Slot];
			const FAcRuntimePaletteIndexMap& Indices = *Paint.Map;
			if (Indices.Width <= 0 || Indices.Height <= 0 || Indices.Indices.Num() != Indices.Width * Indices.Height)
			{
				continue;
			}
			// The Local material samples V flipped (VFlip); the index rows run top-down.
			const FVector2f Uv = Map.Uvs[Texel];
			const float U = Uv.X - FMath::FloorToFloat(Uv.X);
			const float V = (1.0f - Uv.Y) - FMath::FloorToFloat(1.0f - Uv.Y);
			const float X = U * Indices.Width - 0.5f;
			const float Y = V * Indices.Height - 0.5f;
			const int32 X0 = FMath::FloorToInt32(X);
			const int32 Y0 = FMath::FloorToInt32(Y);
			const float FracX = X - X0;
			const float FracY = Y - Y0;
			float Coverage = 0.0f;
			FLinearColor Color(0.0f, 0.0f, 0.0f, 0.0f);
			for (int32 Corner = 0; Corner < 4; ++Corner)
			{
				const int32 CornerX = ((X0 + (Corner & 1)) % Indices.Width + Indices.Width) % Indices.Width;
				const int32 CornerY = ((Y0 + (Corner >> 1)) % Indices.Height + Indices.Height) % Indices.Height;
				const float Weight = ((Corner & 1) ? FracX : 1.0f - FracX) * ((Corner >> 1) ? FracY : 1.0f - FracY);
				const uint16 Index = Indices.Indices[CornerY * Indices.Width + CornerX];
				if (Weight <= 0.0f || !AcIsCreatureMarkIndex(Index, Paint.bClipmap, Marks))
				{
					continue;
				}
				Coverage += Weight;
				Color += AcMarkingLinear(Paint.Colors[FMath::Min<int32>(Index, Paint.Colors.Num() - 1)]) * Weight;
			}
			// A mark's edge falls where half the neighbouring retail texels are marks, not across a texel.
			const float Alpha = FMath::SmoothStep(0.3f, 0.7f, Coverage);
			if (Alpha <= 0.0f)
			{
				continue;
			}
			Color = (Color / Coverage) * Brightness;
			FColor Pixel = FLinearColor(FMath::Clamp(Color.R, 0.0f, 1.0f), FMath::Clamp(Color.G, 0.0f, 1.0f),
				FMath::Clamp(Color.B, 0.0f, 1.0f)).ToFColorSRGB();
			Pixel.A = static_cast<uint8>(FMath::RoundToInt32(Alpha * 255.0f));
			OutPixels[Texel] = Pixel;
			bMarked = true;
		}
	}, EParallelForFlags::BackgroundPriority);
	return bMarked;
}
