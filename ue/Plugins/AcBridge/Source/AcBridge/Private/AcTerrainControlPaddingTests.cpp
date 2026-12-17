#include "AcTerrainControlPadding.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTerrainControlPaddingTest,
    "Mattekar.World.Terrain.ControlPadding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcTerrainControlPaddingTest::RunTest(const FString& Parameters)
{
    constexpr int32 N = 8, Bpt = 2;
    for (int32 Padding : {1, 3, 4})
    {
        const int32 M = N + 2 * Padding;
        TArray<uint8> Padded;
        Padded.SetNumZeroed(M * M * Bpt);
        for (int32 Dy = -1; Dy <= 1; ++Dy)
            for (int32 Dx = -1; Dx <= 1; ++Dx)
            {
                TArray<uint8> Source;
                Source.SetNumUninitialized(N * N * Bpt);
                for (int32 Y = 0; Y < N; ++Y)
                    for (int32 X = 0; X < N; ++X)
                    {
                        Source[(Y * N + X) * Bpt] = 32 + Dx * N + X;
                        Source[(Y * N + X) * Bpt + 1] = 32 + Dy * N + Y;
                    }
                CopyTerrainControlSection(Padded, Source, N, Bpt, Padding, Dx, Dy, true);
            }
        for (int32 Y = 0; Y < M; ++Y)
            for (int32 X = 0; X < M; ++X)
            {
                TestEqual(TEXT("Horizontal neighbour continuity"), int32(Padded[(Y * M + X) * Bpt]), 32 + X - Padding);
                TestEqual(TEXT("Vertical neighbour continuity"), int32(Padded[(Y * M + X) * Bpt + 1]), 32 + Y - Padding);
            }
        TArray<uint8> Center;
        Center.SetNumUninitialized(N * N * Bpt);
        for (int32 I = 0; I < N * N; ++I)
        {
            Center[I * Bpt] = I % N;
            Center[I * Bpt + 1] = I / N;
        }
        for (int32 Dy = -1; Dy <= 1; ++Dy)
            for (int32 Dx = -1; Dx <= 1; ++Dx)
                CopyTerrainControlSection(Padded, Center, N, Bpt, Padding, Dx, Dy, false);
        for (int32 Y = 0; Y < M; ++Y)
            for (int32 X = 0; X < M; ++X)
            {
                TestEqual(TEXT("Missing neighbour clamps X"), int32(Padded[(Y * M + X) * Bpt]), FMath::Clamp(X - Padding, 0, N - 1));
                TestEqual(TEXT("Missing neighbour clamps Y"), int32(Padded[(Y * M + X) * Bpt + 1]), FMath::Clamp(Y - Padding, 0, N - 1));
            }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTerrainControlWinterAffinityTest,
    "Mattekar.World.Terrain.ControlWinterAffinity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcTerrainControlWinterAffinityTest::RunTest(const FString& Parameters)
{
    constexpr int32 Size = 32;
    TArray<uint8> Idx;
    TArray<uint8> Wt;
    Idx.SetNumZeroed(Size * Size * 2);
    Wt.SetNumZeroed(Size * Size * 2);
    const auto Paint = [&Idx, &Wt](uint8 West, uint8 East)
    {
        for (int32 Y = 0; Y < Size; ++Y)
        {
            for (int32 X = 0; X < Size; ++X)
            {
                const int32 I = Y * Size + X;
                Idx[I * 2] = X < 16 ? West : East;
                Idx[I * 2 + 1] = Idx[I * 2];
                Wt[I * 2] = 0;
                Wt[I * 2 + 1] = static_cast<uint8>(X * 5);
            }
        }
    };
    const auto Row = [](const TArray<uint8>& Rgba, int32 X, int32 Channel) { return int32(Rgba[(16 * Size + X) * 4 + Channel]); };

    // Uniform grassland block: affinity is 255 everywhere and the seam mask is 0 everywhere.
    Paint(1, 1);
    TArray<uint8> UniformRgba;
    BuildControlWeightRgbaPlane(Idx, Wt, Size, 2, UniformRgba);
    TestEqual(TEXT("Uniform RGBA byte count"), UniformRgba.Num(), Size * Size * 4);
    for (int32 I = 0; I < Size * Size; ++I)
    {
        TestEqual(TEXT("Uniform grassland affinity"), int32(UniformRgba[I * 4 + 2]), 255);
        TestEqual(TEXT("Uniform grassland seam mask is zero"), int32(UniformRgba[I * 4 + 3]), 0);
    }

    // #8579: sand (no cover) beside grassland feathers over a few metres; each keeps its cover away from the seam.
    Paint(10, 1);
    TArray<uint8> SplitRgba;
    BuildControlWeightRgbaPlane(Idx, Wt, Size, 2, SplitRgba);
    TestEqual(TEXT("Sand away from the seam keeps no cover"), Row(SplitRgba, 10, 2), 0);
    TestEqual(TEXT("Grass away from the seam keeps full cover"), Row(SplitRgba, 21, 2), 255);
    TestTrue(TEXT("The sand edge takes some snow"), Row(SplitRgba, 15, 2) > 40 && Row(SplitRgba, 15, 2) < 128);
    TestTrue(TEXT("The grass edge thins"), Row(SplitRgba, 16, 2) > 128 && Row(SplitRgba, 16, 2) < 215);
    TestTrue(TEXT("The falloff spans more than two texels"), Row(SplitRgba, 13, 2) > 0 && Row(SplitRgba, 18, 2) < 255);
    for (int32 X = 1; X < Size; ++X)
    {
        TestTrue(TEXT("The falloff never reverses"), Row(SplitRgba, X, 2) >= Row(SplitRgba, X - 1, 2));
    }
    TestEqual(TEXT("Outside the seam band on the sand side the mask is 0"), Row(SplitRgba, 7, 3), 0);
    TestEqual(TEXT("The seam band starts within the meander of a changing texel"), Row(SplitRgba, 8, 3), 255);
    TestEqual(TEXT("The seam band ends within the meander of a changing texel"), Row(SplitRgba, 23, 3), 255);
    TestEqual(TEXT("Outside the seam band on the grass side the mask is 0"), Row(SplitRgba, 24, 3), 0);
    TestEqual(TEXT("RoadCov in G is untouched"), Row(SplitRgba, 7, 1), 35);

    // Water keeps its edge: grass on the bank keeps full cover and the water none.
    Paint(20, 1);
    TArray<uint8> ShoreRgba;
    BuildControlWeightRgbaPlane(Idx, Wt, Size, 2, ShoreRgba);
    TestEqual(TEXT("Water stays without cover"), Row(ShoreRgba, 15, 2), 0);
    TestEqual(TEXT("The bank keeps full cover"), Row(ShoreRgba, 16, 2), 255);

    // Legacy v1 format (4 bytes per texel with constant legacy bytes 2..3) must produce identical RGBA output.
    Paint(10, 1);
    TArray<uint8> IdxV1;
    TArray<uint8> WtV1;
    IdxV1.SetNumUninitialized(Size * Size * 4);
    WtV1.SetNumUninitialized(Size * Size * 4);
    for (int32 I = 0; I < Size * Size; ++I)
    {
        IdxV1[I * 4] = Idx[I * 2];
        IdxV1[I * 4 + 1] = Idx[I * 2 + 1];
        IdxV1[I * 4 + 2] = 77;
        IdxV1[I * 4 + 3] = 255;
        WtV1[I * 4] = Wt[I * 2];
        WtV1[I * 4 + 1] = Wt[I * 2 + 1];
        WtV1[I * 4 + 2] = 123;
        WtV1[I * 4 + 3] = 255;
    }
    TArray<uint8> SplitV1Rgba;
    BuildControlWeightRgbaPlane(IdxV1, WtV1, Size, 4, SplitV1Rgba);
    TestEqual(TEXT("v1 RGBA matches v2/v3 RGBA byte for byte"), SplitV1Rgba, SplitRgba);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTerrainControlPlazaTest,
    "Mattekar.World.Terrain.ControlPlaza", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcTerrainControlPlazaTest::RunTest(const FString& Parameters)
{
    // #8579: a 16-texel (24 m) paved plaza, a cell whose four corners are road, in grassland.
    constexpr int32 Size = 32;
    TArray<uint8> Idx;
    TArray<uint8> Wt;
    Idx.SetNumZeroed(Size * Size * 2);
    Wt.SetNumZeroed(Size * Size * 2);
    for (int32 Y = 0; Y < Size; ++Y)
    {
        for (int32 X = 0; X < Size; ++X)
        {
            const int32 I = Y * Size + X;
            const bool bPlaza = X >= 8 && X < 24 && Y >= 8 && Y < 24;
            Idx[I * 2] = bPlaza ? PlazaTerrainType : 1;
            Idx[I * 2 + 1] = Idx[I * 2];
            Wt[I * 2 + 1] = bPlaza ? 255 : 0;
        }
    }
    TArray<uint8> Rgba;
    BuildControlIdxRgbaPlane(Idx, Wt, Size, 2, Rgba);
    const auto At = [&Rgba](int32 X, int32 Y, int32 Channel) { return int32(Rgba[(Y * Size + X) * 4 + Channel]); };
    TestEqual(TEXT("The type indices are kept"), At(16, 16, 0), int32(PlazaTerrainType));
    TestEqual(TEXT("The grass type is kept"), At(2, 16, 1), 1);
    TestEqual(TEXT("The plaza reaches its whole paving"), At(16, 16, 2), 255);
    TestTrue(TEXT("The plaza reaches the paving edge"), At(8, 16, 2) > 230);
    TestTrue(TEXT("The plaza reach fades into the grass"), At(0, 16, 2) < 16);
    TestTrue(TEXT("The plaza's centre is its trodden core"), At(16, 16, 3) > 180);
    TestTrue(TEXT("The paving edge is not core"), At(8, 16, 3) < 60);
    TestEqual(TEXT("The grass is not core"), At(2, 16, 3), 0);

    // Ordinary roads (road overlays on grass) are no plaza.
    for (int32 I = 0; I < Size * Size; ++I)
    {
        Idx[I * 2] = 1;
        Idx[I * 2 + 1] = 1;
    }
    BuildControlIdxRgbaPlane(Idx, Wt, Size, 2, Rgba);
    TestEqual(TEXT("A road is no plaza"), At(16, 16, 2), 0);
    TestEqual(TEXT("A road has no core"), At(16, 16, 3), 0);

    // A uniform block that is all plaza (the 1x1 streaming fast path) is reach and core throughout.
    const TArray<uint8> UniformIdx({PlazaTerrainType, PlazaTerrainType});
    const TArray<uint8> UniformWt({0, 0});
    BuildControlIdxRgbaPlane(UniformIdx, UniformWt, 1, 2, Rgba);
    TestEqual(TEXT("A uniform plaza keeps its type"), int32(Rgba[0]), int32(PlazaTerrainType));
    TestEqual(TEXT("A uniform plaza is all reach"), int32(Rgba[2]), 255);
    TestEqual(TEXT("A uniform plaza is all core"), int32(Rgba[3]), 255);
    return true;
}
#endif
