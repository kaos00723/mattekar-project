#include "AcCreatureMarkings.h"
#include "AcRuntimeSkeletalAssembly.h"
#include "Async/ParallelFor.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureMarkingsTest,
	"AcBridge.CreaturePilot.Markings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

static FAcMarkingTriangle AcMarkingTestTriangle(float Z, int32 Part, int32 Slot)
{
	// The unit square's lower-left half in the XY plane, its UVs equal to its X and Y.
	FAcMarkingTriangle Triangle;
	Triangle.A = FVector3f(0.0f, 0.0f, Z);
	Triangle.B = FVector3f(1.0f, 0.0f, Z);
	Triangle.C = FVector3f(0.0f, 1.0f, Z);
	Triangle.UvA = FVector2f(0.0f, 0.0f);
	Triangle.UvB = FVector2f(1.0f, 0.0f);
	Triangle.UvC = FVector2f(0.0f, 1.0f);
	Triangle.Part = Part;
	Triangle.Slot = Slot;
	return Triangle;
}

bool FAcCreatureMarkingsTest::RunTest(const FString& Parameters)
{
	// Part 0's Local triangle lies nearer the authored surface than part 1's, but the authored
	// triangle rides part 1, so its texels take part 1's paint.
	const TArray<FAcMarkingTriangle> Local = {AcMarkingTestTriangle(0.04f, 0, 0), AcMarkingTestTriangle(0.1f, 1, 1)};
	const FAcCreatureMarkingMap Map = AcBuildCreatureMarkingMap({AcMarkingTestTriangle(0.05f, 1, INDEX_NONE)}, Local, 16);
	TestEqual(TEXT("the map covers the requested texels"), Map.Slots.Num(), 16 * 16);
	const int32 Inside = 2 * 16 + 3;   // row 2 (V), column 3 (U): inside the lower-left half
	TestEqual(TEXT("an authored texel takes the Local triangle of its own part"), static_cast<int32>(Map.Slots[Inside]), 1);
	TestTrue(TEXT("its Local UV is the matching point"), Map.Uvs[Inside].Equals(FVector2f(3.5f / 16.0f, 2.5f / 16.0f), 0.001f));
	TestEqual(TEXT("texels far past the authored chart stay empty"), static_cast<int32>(Map.Slots[15 * 16 + 15]),
		static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("a chart grows a texel past its edge"), Map.Slots[9 * 16 + 8] != INDEX_NONE);
	// An authored part twice as tall as its Local part (a longer snout and jaw under the same eyes) keeps its
	// heights: a point takes the Local paint at its own height, so the band under retail's eyes stays under
	// the authored eyes rather than sliding down to the mouth with a stretched part.
	auto Upright = [](const FAcMarkingTriangle& Flat, float Y, float Height)
	{
		// The flat triangle stood up in the XZ plane at depth Y, Height tall; UVs unchanged.
		FAcMarkingTriangle Out = Flat;
		for (FVector3f* Corner : {&Out.A, &Out.B, &Out.C}) { *Corner = FVector3f(Corner->X, Y, Corner->Y * Height); }
		return Out;
	};
	const FAcMarkingTriangle Retail = Upright(AcMarkingTestTriangle(0.0f, 1, 1), 0.1f, 1.0f);
	const FAcCreatureMarkingMap Taller = AcBuildCreatureMarkingMap({Upright(AcMarkingTestTriangle(0.0f, 1, INDEX_NONE), 0.05f, 2.0f)},
		{Retail}, 16);
	const int32 Up = 1 * 16 + 11;   // u = 0.72, v = 0.09: authored height 0.19, so 0.19 up the Local part too
	TestTrue(*FString::Printf(TEXT("a taller authored part takes paint at its own height (%s)"), *Taller.Uvs[Up].ToString()),
		Taller.Uvs[Up].Equals(FVector2f(11.5f / 16.0f, 3.0f / 16.0f), 0.001f));
	// A part's mark shift reads its paint that much higher: a texel at height 0.19 takes the Local paint at 0.44.
	const FAcCreatureMarkingMap Shifted = AcBuildCreatureMarkingMap({Upright(AcMarkingTestTriangle(0.0f, 1, INDEX_NONE), 0.05f, 2.0f)},
		{Retail}, 16, TMap<int32, float>{{1, 0.25f}});
	const int32 LowTexel = 1 * 16 + 3;   // u = 0.22, v = 0.09
	TestTrue(*FString::Printf(TEXT("a shifted part reads its paint higher (%s)"), *Shifted.Uvs[LowTexel].ToString()),
		Shifted.Uvs[LowTexel].Equals(FVector2f(3.5f / 16.0f, 3.0f / 16.0f + 0.25f), 0.001f));
	const FAcCreatureMarkingMap Orphan = AcBuildCreatureMarkingMap({AcMarkingTestTriangle(0.05f, 5, INDEX_NONE)}, Local, 16);
	TestEqual(TEXT("a part with no Local triangles takes the nearest of any"), static_cast<int32>(Orphan.Slots[Inside]), 0);
	TestTrue(TEXT("nothing to project onto builds nothing"), AcBuildCreatureMarkingMap({AcMarkingTestTriangle(0.0f, 0, 0)}, {}, 16).IsEmpty());

	// Slot 0 is a mark (index 100) left and plain skin (index 1500) right; slot 1 is all skin.
	FAcRuntimePaletteIndexMap Painted;
	Painted.Width = 2; Painted.Height = 1;
	Painted.Indices = {100, 1500};
	FAcRuntimePaletteIndexMap Plain;
	Plain.Width = 1; Plain.Height = 1;
	Plain.Indices = {1500};
	TArray<uint32> Colors;
	Colors.Init(0xFF404040u, 2048);
	Colors[100] = 0xFF808080u;   // a mid-grey mark
	FAcCreatureMarkingMap Probe;
	Probe.Size = 2;
	Probe.Slots = {0, 0, 1, INDEX_NONE};
	// The left retail texel's centre, the boundary between the two, and anywhere on the plain slot.
	Probe.Uvs = {FVector2f(0.25f, 0.5f), FVector2f(0.5f, 0.5f), FVector2f(0.5f, 0.5f), FVector2f::ZeroVector};
	const TArray<FAcMarkingSlotPaint> Slots = {{&Painted, Colors, false}, {&Plain, Colors, false}};
	const TArray<TRange<int32>> Marks = {TRange<int32>(TRangeBound<int32>::Inclusive(96), TRangeBound<int32>::Exclusive(256))};
	TArray<FColor> Pixels;
	TestTrue(TEXT("a marked variant paints"), AcComposeCreatureMarkings(Probe, Slots, Marks, 1.0f, Pixels));
	TestEqual(TEXT("a texel on a mark is opaque"), static_cast<int32>(Pixels[0].A), 255);
	TestEqual(TEXT("in the mark's colour"), Pixels[0].R, static_cast<uint8>(0x80));
	TestTrue(TEXT("half a mark draws half covered"), FMath::Abs(static_cast<int32>(Pixels[1].A) - 128) <= 1);
	TestEqual(TEXT("plain skin draws no mark"), static_cast<int32>(Pixels[2].A), 0);
	TestEqual(TEXT("an empty texel draws no mark"), static_cast<int32>(Pixels[3].A), 0);
	AcComposeCreatureMarkings(Probe, Slots, Marks, 2.0f, Pixels);
	TestTrue(TEXT("brightness lifts the mark into the authored exposure"), Pixels[0].R > 0x80);
	TestFalse(TEXT("no marks, no overlay"), AcComposeCreatureMarkings(Probe, Slots, {}, 1.0f, Pixels));
	const TArray<FAcMarkingSlotPaint> Unpainted = {{&Plain, Colors, false}, {&Plain, Colors, false}};
	TestFalse(TEXT("a variant that paints no mark range draws nothing"), AcComposeCreatureMarkings(Probe, Unpainted, Marks, 1.0f, Pixels));
	FAcRuntimePaletteIndexMap Keyed;
	Keyed.Width = 1; Keyed.Height = 1;
	Keyed.Indices = {3};
	const TArray<TRange<int32>> Low = {TRange<int32>(TRangeBound<int32>::Inclusive(0), TRangeBound<int32>::Exclusive(8))};
	const TArray<FAcMarkingSlotPaint> Clipped = {{&Keyed, Colors, true}, {&Keyed, Colors, true}};
	TestFalse(TEXT("a clip map's key indices are transparent, never marks"), AcComposeCreatureMarkings(Probe, Clipped, Low, 1.0f, Pixels));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureMarkingLookupTest,
	"AcBridge.CreaturePilot.MarkingsLookup", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

/** What the map's nearest-triangle lookup must equal: every Local triangle the texel may take, tried in order, the first of
 *  the nearest winning. Answers one Local triangle's slot and UV for a point. */
static void AcScanMarkingTriangles(const FVector& Point, int32 Part, TConstArrayView<FAcMarkingTriangle> Local, int16& OutSlot,
	FVector2f& OutUv)
{
	const bool bOwnPart = Local.ContainsByPredicate([Part](const FAcMarkingTriangle& Triangle) { return Triangle.Part == Part; });
	double Best = TNumericLimits<double>::Max();
	const FAcMarkingTriangle* Nearest = nullptr;
	FVector Closest = FVector::ZeroVector;
	for (const FAcMarkingTriangle& Triangle : Local)
	{
		if (bOwnPart && Triangle.Part != Part) { continue; }
		const FVector Candidate = FMath::ClosestPointOnTriangleToPoint(Point, FVector(Triangle.A), FVector(Triangle.B),
			FVector(Triangle.C));
		const double Distance = FVector::DistSquared(Candidate, Point);
		if (Distance < Best)
		{
			Best = Distance;
			Nearest = &Triangle;
			Closest = Candidate;
		}
	}
	if (!Nearest) { return; }
	const FVector Weights = FMath::ComputeBaryCentric2D(Closest, FVector(Nearest->A), FVector(Nearest->B), FVector(Nearest->C));
	OutSlot = static_cast<int16>(Nearest->Slot);
	OutUv = Nearest->UvA * static_cast<float>(Weights.X) + Nearest->UvB * static_cast<float>(Weights.Y) +
		Nearest->UvC * static_cast<float>(Weights.Z);
}

/** A lumpy ball of 2 * Rings * Rings triangles whose UVs fill the unit square. Its lower half rides Part, its upper Part + 1;
 *  Slot numbers the triangles from FirstSlot, so two maps agree only when they chose the same triangle. */
static void AcAddMarkingBall(int32 Rings, float Radius, int32 Part, int32 FirstSlot, TArray<FAcMarkingTriangle>& Out)
{
	const auto Corner = [Rings, Radius](int32 U, int32 V, FVector3f& OutPoint, FVector2f& OutUv)
	{
		OutUv = FVector2f(static_cast<float>(U) / Rings, static_cast<float>(V) / Rings);
		const float Around = OutUv.X * UE_TWO_PI;
		const float Up = OutUv.Y * UE_PI;
		const float Lump = Radius * (1.0f + 0.15f * FMath::Sin(5.0f * Around) * FMath::Sin(4.0f * Up));
		OutPoint = FVector3f(FMath::Cos(Around) * FMath::Sin(Up), FMath::Sin(Around) * FMath::Sin(Up), -FMath::Cos(Up)) * Lump;
	};
	for (int32 V = 0; V < Rings; ++V)
	{
		for (int32 U = 0; U < Rings; ++U)
		{
			for (int32 Half = 0; Half < 2; ++Half)
			{
				FAcMarkingTriangle Triangle;
				Corner(U + Half, V + Half, Triangle.A, Triangle.UvA);
				Corner(U + 1, V, Triangle.B, Triangle.UvB);
				Corner(U, V + 1, Triangle.C, Triangle.UvC);
				Triangle.Part = Part + (V * 2 >= Rings ? 1 : 0);
				Triangle.Slot = FirstSlot + Out.Num();
				Out.Add(Triangle);
			}
		}
	}
}

bool FAcCreatureMarkingLookupTest::RunTest(const FString& Parameters)
{
	// Local: a ball whose poles are collapsed triangles, then the same ball again, so every texel ties between two triangles
	// at least; the authored one ends on the same corners, so its texels also land on shared edges and corners.
	TArray<FAcMarkingTriangle> Local, Coincident, Larger;
	AcAddMarkingBall(16, 50.0f, 0, 0, Local);
	AcAddMarkingBall(16, 50.0f, 0, 0, Local);
	AcAddMarkingBall(16, 50.0f, 0, 0, Coincident);
	AcAddMarkingBall(24, 57.0f, 0, 0, Larger);
	// The collapsed ones win every texel of their part under the engine's test (it answers the point itself), so the maps
	// that reach the tree leave them out.
	TArray<FAcMarkingTriangle> Sound = Local.FilterByPredicate([](const FAcMarkingTriangle& Triangle)
	{
		return FVector3f::CrossProduct(Triangle.B - Triangle.A, Triangle.C - Triangle.A).SizeSquared() > 1e-3f;
	});
	TestTrue(TEXT("the ball has collapsed triangles"), Sound.Num() < Local.Num());
	// A sliver and a speck too small to have a normal, among sound ones.
	TArray<FAcMarkingTriangle> Slivers = Sound;
	Slivers[40].C = Slivers[40].B + (Slivers[40].A - Slivers[40].B) * 0.5f + FVector3f(0.0f, 0.0f, 2e-4f);
	Slivers[90].B = Slivers[90].A + FVector3f(5e-3f, 0.0f, 0.0f);
	Slivers[90].C = Slivers[90].A + FVector3f(0.0f, 5e-3f, 0.0f);

	// Every covered texel, before the map grows past its charts: its point by the map's own rasterization, then the scan.
	constexpr int32 Size = 96;
	const auto Compare = [this](const TCHAR* What, TConstArrayView<FAcMarkingTriangle> Authored,
		TConstArrayView<FAcMarkingTriangle> LocalTriangles, const TMap<int32, float>& Shifts)
	{
		const FAcCreatureMarkingMap Map = AcBuildCreatureMarkingMap(Authored, LocalTriangles, Size, Shifts);
		TArray<int16> Slots;
		TArray<FVector2f> Uvs;
		TBitArray<> Covered(false, Size * Size);
		Slots.Init(INDEX_NONE, Size * Size);
		Uvs.Init(FVector2f::ZeroVector, Size * Size);
		TArray<TPair<FVector, int32>> Points;
		Points.SetNum(Size * Size);
		for (const FAcMarkingTriangle& Triangle : Authored)
		{
			const FVector2f A = Triangle.UvA * Size - FVector2f(0.5f, 0.5f);
			const FVector2f B = Triangle.UvB * Size - FVector2f(0.5f, 0.5f);
			const FVector2f C = Triangle.UvC * Size - FVector2f(0.5f, 0.5f);
			const float Area = (B.Y - C.Y) * (A.X - C.X) + (C.X - B.X) * (A.Y - C.Y);
			for (int32 Texel = 0; Texel < Size * Size; ++Texel)
			{
				const int32 X = Texel % Size;
				const int32 Y = Texel / Size;
				const float WeightA = ((B.Y - C.Y) * (X - C.X) + (C.X - B.X) * (Y - C.Y)) / Area;
				const float WeightB = ((C.Y - A.Y) * (X - C.X) + (A.X - C.X) * (Y - C.Y)) / Area;
				const float WeightC = 1.0f - WeightA - WeightB;
				if (WeightA < -1e-6f || WeightB < -1e-6f || WeightC < -1e-6f) { continue; }
				const float* Shift = Shifts.Find(Triangle.Part);
				Points[Texel] = {FVector(Triangle.A * WeightA + Triangle.B * WeightB + Triangle.C * WeightC +
					FVector3f(0.0f, 0.0f, Shift ? *Shift : 0.0f)), Triangle.Part};
				Covered[Texel] = true;
			}
		}
		ParallelFor(Size * Size, [&](int32 Texel)
		{
			if (Covered[Texel])
			{
				AcScanMarkingTriangles(Points[Texel].Key, Points[Texel].Value, LocalTriangles, Slots[Texel], Uvs[Texel]);
			}
		});
		int32 Compared = 0, Different = 0;
		for (int32 Texel = 0; Texel < Size * Size; ++Texel)
		{
			if (!Covered[Texel]) { continue; }
			++Compared;
			Different += Map.Slots[Texel] != Slots[Texel] ||
				FMemory::Memcmp(&Map.Uvs[Texel], &Uvs[Texel], sizeof(FVector2f)) != 0 ? 1 : 0;
		}
		TestTrue(*FString::Printf(TEXT("%s: texels compared"), What), Compared > Size * Size / 2);
		TestEqual(*FString::Printf(TEXT("%s: texels that differ from the scan"), What), Different, 0);
	};
	Compare(TEXT("a larger body"), Larger, Sound, {});
	Compare(TEXT("ties on the same surface"), Coincident, Sound, {});
	Compare(TEXT("collapsed Local triangles"), Larger, Local, {});
	Compare(TEXT("a sliver and a speck"), Larger, Slivers, {});
	Compare(TEXT("shifted parts"), Larger, Sound, {{0, 7.5f}, {1, -12.0f}});
	TArray<FAcMarkingTriangle> Orphan = Larger;
	for (FAcMarkingTriangle& Triangle : Orphan) { Triangle.Part += 1; }
	Compare(TEXT("a part with no Local triangles"), Orphan, Sound, {});
	return true;
}
#endif
