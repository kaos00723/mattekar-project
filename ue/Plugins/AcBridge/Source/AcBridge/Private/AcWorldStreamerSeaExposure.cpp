#include "AcWorldStreamer.h"
#include "AcWorldStreamerState.h"

#include "AcBridgeLog.h"
#include "AcWorldStreamerHelpers.h"
#include "Async/ParallelFor.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

// One texel per 24 m terrain vertex. Both water owners and the audio
// listener use this same lattice, even across a streaming boundary.
static constexpr int32 SeaCellsPerBlock = 8;
static constexpr int32 SeaGridSide = 256 * SeaCellsPerBlock;
static constexpr int32 FetchRadius = 42; // just over a kilometre

// The input has a dry border one ray long. Measure uninterrupted sea
// in all directions. A headland blocks a ray even with ocean behind it.
static void MeasureSeaExposure(const TArray<uint8>& Sea, int32 Side, TArray<uint8>& OutExposure)
{
	const int32 Stride = Side + 2 * FetchRadius;
	check(Sea.Num() == Stride * Stride);
	constexpr int32 Directions = 32;
	int32 Offsets[Directions][FetchRadius];
	for (int32 Direction = 0; Direction < Directions; ++Direction)
	{
		const double Angle = Direction * UE_DOUBLE_TWO_PI / Directions;
		for (int32 Step = 1; Step <= FetchRadius; ++Step)
		{
			Offsets[Direction][Step - 1] = FMath::RoundToInt(Step * FMath::Cos(Angle))
				+ Stride * FMath::RoundToInt(Step * FMath::Sin(Angle));
		}
	}

	// Short paths across ponds carry no swell. An unobstructed half
	// horizon gives a beach the full open-coast wave recipe.
	float Energy[FetchRadius + 1];
	for (int32 Length = 0; Length <= FetchRadius; ++Length)
	{
		Energy[Length] = FMath::SmoothStep(8.0f, static_cast<float>(FetchRadius), static_cast<float>(Length));
	}
	constexpr float FullCoast = Directions * 0.46f;
	TArray<uint8> Raw;
	Raw.SetNumZeroed(Sea.Num());
	ParallelFor(Side, [&](int32 Y)
	{
		const int32 Start = (Y + FetchRadius) * Stride + FetchRadius;
		for (int32 Index = Start; Index < Start + Side; ++Index)
		{
			if (!Sea[Index])
			{
				continue;
			}
			const uint8* Centre = Sea.GetData() + Index;
			float Sum = 0.0f;
			for (const int32 (&Ray)[FetchRadius] : Offsets)
			{
				int32 Length = 0;
				while (Length < FetchRadius && Centre[Ray[Length]])
				{
					++Length;
				}
				Sum += Energy[Length];
				if (Sum >= FullCoast)
				{
					break;
				}
			}
			Raw[Index] = static_cast<uint8>(FMath::RoundToInt(255.0f * FMath::SmoothStep(0.0f, FullCoast, Sum)));
		}
	});

	// Average only over sea. Extend the result onto the first dry vertex
	// so bilinear filtering does not extinguish the wash at every beach.
	OutExposure.SetNumUninitialized(Side * Side);
	ParallelFor(Side, [&](int32 Y)
	{
		for (int32 X = 0; X < Side; ++X)
		{
			const int32 Centre = (Y + FetchRadius) * Stride + X + FetchRadius;
			int32 Count = 0;
			int32 Total = 0;
			for (int32 Row = Centre - Stride; Row <= Centre + Stride; Row += Stride)
			{
				Count += Sea[Row - 1] + Sea[Row] + Sea[Row + 1];
				Total += Raw[Row - 1] + Raw[Row] + Raw[Row + 1];
			}
			OutExposure[Y * Side + X] = Count ? static_cast<uint8>((Total + Count / 2) / Count) : 0;
		}
	});
}

void UAcWorldStreamer::BuildSeaExposure()
{
	State().SeaExposure.Reset();
	SeaExposureTexture = nullptr;
	if (State().WorldTerrain.IsEmpty() || State().WorldVertexDim != SeaCellsPerBlock + 1)
	{
		return;
	}
	const double Start = FPlatformTime::Seconds();
	constexpr int32 Stride = SeaGridSide + 2 * FetchRadius;
	TArray<uint8> Sea;
	Sea.SetNumZeroed(Stride * Stride);
	for (const TPair<uint32, FAcLandblockTerrain>& Pair : State().WorldTerrain)
	{
		if (Pair.Value.Terrain.Num() != State().WorldVertexDim * State().WorldVertexDim)
		{
			continue;
		}
		const int32 X = FetchRadius + ((Pair.Key >> 8) & 255) * SeaCellsPerBlock;
		const int32 Y = FetchRadius + (Pair.Key & 255) * SeaCellsPerBlock;
		for (int32 Column = 0; Column < SeaCellsPerBlock; ++Column)
		{
			for (int32 Row = 0; Row < SeaCellsPerBlock; ++Row)
			{
				const uint8 Type = (Pair.Value.Terrain[Column * State().WorldVertexDim + Row] >> 2) & 31;
				Sea[(Y + Row) * Stride + X + Column] = Type >= 0x12 && Type <= 0x14;
			}
		}
	}
	MeasureSeaExposure(Sea, SeaGridSide, State().SeaExposure);
	SeaExposureTexture = AcWorldStreamerPrivate::MakeControlTexture(SeaGridSide, State().SeaExposure.GetData(), 1, false);
	UE_LOG(LogAcWorldStream, Log, TEXT("Sea exposure: %.1f ms"), (FPlatformTime::Seconds() - Start) * 1000.0);
}

float UAcWorldStreamer::GetSeaExposure(int32 GridX, int32 GridY) const
{
	if (State().SeaExposure.IsEmpty())
	{
		return 1.0f;
	}
	const int32 X = FMath::Clamp(GridX, 0, SeaGridSide - 1);
	const int32 Y = FMath::Clamp(GridY, 0, SeaGridSide - 1);
	return State().SeaExposure[Y * SeaGridSide + X] / 255.0f;
}

void UAcWorldStreamer::BindSeaExposure(UMaterialInstanceDynamic& Material) const
{
	if (SeaExposureTexture)
	{
		Material.SetTextureParameterValue(TEXT("WaterSeaExposure"), SeaExposureTexture);
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeaExposureTest, "Mattekar.Water.SeaExposure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeaExposureTest::RunTest(const FString& Parameters)
{
	constexpr int32 Side = 128;
	constexpr int32 Stride = Side + 2 * FetchRadius;
	TArray<uint8> Sea;
	Sea.SetNumZeroed(Stride * Stride);
	const auto Flood = [&](int32 X, int32 Y)
	{
		Sea[(Y + FetchRadius) * Stride + X + FetchRadius] = 1;
	};
	// Ocean to the west, a basin behind a spit, and one isolated pool.
	for (int32 Y = 0; Y < Side; ++Y)
	{
		for (int32 X = 0; X < 64; ++X)
		{
			Flood(X, Y);
		}
	}
	for (int32 X = 66; X <= 82; ++X)
	{
		for (int32 Y = 56; Y <= 72; ++Y)
		{
			Flood(X, Y);
		}
	}
	Flood(110, 33);
	TArray<uint8> Field;
	MeasureSeaExposure(Sea, Side, Field);
	TestEqual(TEXT("A single sea vertex has no surf"), Field[33 * Side + 110], uint8(0));
	TestEqual(TEXT("Exposed beach retains swell"), Field[64 * Side + 63], uint8(255));
	TestEqual(TEXT("Wash reaches the first dry vertex"), Field[64 * Side + 64], uint8(255));
	const int32 Bank = 64 * Side + 82;
	const uint8 Closed = Field[Bank];
	for (int32 Y = 61; Y <= 67; ++Y)
	{
		Flood(64, Y);
		Flood(65, Y);
	}
	MeasureSeaExposure(Sea, Side, Field);
	TestTrue(TEXT("Opening the inlet lets swell through"), Field[Bank] > Closed);
	TestTrue(TEXT("The mouth is livelier than the sheltered bank"), Field[64 * Side + 66] > Field[Bank]);
	TestTrue(TEXT("Shelter persists inside a narrow inlet"), Field[Bank] < 80);
	return true;
}
#endif
