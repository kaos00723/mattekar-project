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
    constexpr int32 Size = 16;
    TArray<uint8> Idx;
    TArray<uint8> Wt;
    Idx.SetNumZeroed(Size * Size * 2);
    Wt.SetNumZeroed(Size * Size * 2);

    // Uniform grassland block: raw affinity is 255 everywhere and seam mask is 0 everywhere.
    for (int32 I = 0; I < Size * Size; ++I)
    {
        Idx[I * 2] = 1; // Grassland (affinity 1.0)
        Idx[I * 2 + 1] = 1;
        Wt[I * 2] = 64;  // OverWeight
        Wt[I * 2 + 1] = 128; // RoadCov
    }
    TArray<uint8> UniformRgba;
    BuildControlWeightRgbaPlane(Idx, Wt, Size, 2, UniformRgba);
    TestEqual(TEXT("Uniform RGBA byte count"), UniformRgba.Num(), Size * Size * 4);
    for (int32 I = 0; I < Size * Size; ++I)
    {
        TestEqual(TEXT("Uniform preserves OverWeight"), int32(UniformRgba[I * 4]), 64);
        TestEqual(TEXT("Uniform preserves RoadCov"), int32(UniformRgba[I * 4 + 1]), 128);
        TestEqual(TEXT("Uniform grassland raw affinity"), int32(UniformRgba[I * 4 + 2]), 255);
        TestEqual(TEXT("Uniform grassland seam mask is zero"), int32(UniformRgba[I * 4 + 3]), 0);
    }

    // Half sand (X < 8, affinity 0.0), half grassland (X >= 8, affinity 1.0).
    for (int32 Y = 0; Y < Size; ++Y)
    {
        for (int32 X = 0; X < Size; ++X)
        {
            const int32 I = Y * Size + X;
            const uint8 TerrainType = X < 8 ? 10 : 1; // sand-yellow vs Grassland
            Idx[I * 2] = TerrainType;
            Idx[I * 2 + 1] = TerrainType;
            Wt[I * 2] = 0;
            Wt[I * 2 + 1] = static_cast<uint8>(X * 10);
        }
    }
    TArray<uint8> SplitRgba;
    BuildControlWeightRgbaPlane(Idx, Wt, Size, 2, SplitRgba);
    // Exact per-texel raw affinity in B (no CPU pre-blur, so runtime 5-tap bilinear matches original exactly).
    TestEqual(TEXT("Sand side stores raw affinity 0"), int32(SplitRgba[(8 * Size + 7) * 4 + 2]), 0);
    TestEqual(TEXT("Grass side stores raw affinity 255"), int32(SplitRgba[(8 * Size + 8) * 4 + 2]), 255);
    // Seam mask flags X in [5..10] (+/-3 texels around the X=7|8 boundary) and clears outside.
    TestEqual(TEXT("Outside seam band on sand side (X = 4) has seam mask 0"), int32(SplitRgba[(8 * Size + 4) * 4 + 3]), 0);
    TestEqual(TEXT("Seam band start on sand side (X = 5) flags seam mask"), int32(SplitRgba[(8 * Size + 5) * 4 + 3]), 255);
    TestEqual(TEXT("Left of seam (X = 7) flags seam mask"), int32(SplitRgba[(8 * Size + 7) * 4 + 3]), 255);
    TestEqual(TEXT("Right of seam (X = 8) flags seam mask"), int32(SplitRgba[(8 * Size + 8) * 4 + 3]), 255);
    TestEqual(TEXT("Seam band end on grass side (X = 10) flags seam mask"), int32(SplitRgba[(8 * Size + 10) * 4 + 3]), 255);
    TestEqual(TEXT("Outside seam band on grass side (X = 11) has seam mask 0"), int32(SplitRgba[(8 * Size + 11) * 4 + 3]), 0);
    // RoadCov in G is untouched.
    TestEqual(TEXT("Split preserves RoadCov"), int32(SplitRgba[(8 * Size + 7) * 4 + 1]), 70);

    // Legacy v1 format (4 bytes per texel with constant legacy bytes 2..3) must produce identical RGBA output.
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
#endif
