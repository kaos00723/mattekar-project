#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AcCorpseFootprint.h"

#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCorpseFootprintTest,
	"Mattekar.WorldArt.CorpseFootprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCorpseFootprintTest::RunTest(const FString& Parameters)
{
	const FVector AxisX(1.0, 0.0, 0.0);
	const FVector AxisY(0.0, 1.0, 0.0);
	const double NaN = std::numeric_limits<double>::quiet_NaN();

	// A bone that reads wrong (far off, or not finite) does not stretch the corpse's patch (#7893).
	FAcCorpseBoneBoxV1 Bones(200.0, 25.0);
	Bones.AddBone(FVector(120.0, 10.0, 5.0), AxisX, AxisY);
	Bones.AddBone(FVector(-60.0, -20.0, 5.0), AxisX, AxisY);
	Bones.AddBone(FVector(5000.0, 0.0, 0.0), AxisX, AxisY);
	Bones.AddBone(FVector(NaN, 0.0, 0.0), AxisX, AxisY);
	TestTrue(TEXT("Only the body's bones box the corpse"),
		Bones.GetMin().Equals(FVector2D(-85.0, -45.0)) && Bones.GetMax().Equals(FVector2D(145.0, 35.0)));

	// A body lying flat reaches past its standing reach, and a corpse on a slope has bones well above or
	// below its origin: both still count. Past twice the reach along the ground, a bone is a misread.
	FAcCorpseBoneBoxV1 Reaching(100.0, 25.0);
	Reaching.AddBone(FVector(190.0, 0.0, 0.0), AxisX, AxisY);
	Reaching.AddBone(FVector(0.0, 150.0, 300.0), AxisX, AxisY);
	Reaching.AddBone(FVector(-250.0, 0.0, 0.0), AxisX, AxisY);
	TestTrue(TEXT("A lying body's reach counts, a misread bone does not"),
		Reaching.GetMin().Equals(FVector2D(-25.0, -25.0)) && Reaching.GetMax().Equals(FVector2D(215.0, 175.0)));
	FAcCorpseBoneBoxV1 Stray(100.0, 25.0);
	Stray.AddBone(FVector(NaN, NaN, NaN), AxisX, AxisY);
	TestTrue(TEXT("A corpse with only bad bones has no box"), Stray.IsEmpty());

	// Held: a later frame's smaller box (a bone that read short, or the pose still falling) never
	// replaces the patch, and a corpse settling a few centimetres does not move it.
	FAcCorpseFootprintHoldsV1 Holds;
	Holds.BeginFrame();
	FVector Origin(1000.0, 0.0, 0.0);
	float Yaw = 0.0f;
	FVector2D Min(-50.0, -40.0), Max(150.0, 40.0);
	Holds.Hold(7, Origin, Yaw, Min, Max);
	Holds.BeginFrame();
	Origin = FVector(1010.0, 0.0, 0.0);
	Yaw = 0.01f;
	Min = FVector2D(-20.0, -10.0);
	Max = FVector2D(20.0, 10.0);
	Holds.Hold(7, Origin, Yaw, Min, Max);
	TestTrue(TEXT("A held corpse box does not shrink"),
		Min.Equals(FVector2D(-50.0, -40.0)) && Max.Equals(FVector2D(150.0, 40.0)));
	TestTrue(TEXT("A held corpse box stays where the corpse first lay"),
		Origin.Equals(FVector(1000.0, 0.0, 0.0)) && Yaw == 0.0f);

	// A frame that reads the rig unposed gives a smaller box, displaced from the body: it is ignored
	// rather than stretching the patch past the corpse.
	Holds.BeginFrame();
	Origin = FVector(1000.0, 0.0, 0.0);
	Yaw = 0.0f;
	Min = FVector2D(100.0, -30.0);
	Max = FVector2D(250.0, 30.0);
	Holds.Hold(7, Origin, Yaw, Min, Max);
	TestTrue(TEXT("A smaller displaced box leaves the held box alone"),
		Min.Equals(FVector2D(-50.0, -40.0)) && Max.Equals(FVector2D(150.0, 40.0)));

	// A box covering more ground (the body reaching farther as it falls) takes over, measured from where
	// it is held.
	Holds.BeginFrame();
	Origin = FVector(1010.0, 0.0, 0.0);
	Min = FVector2D(-60.0, -50.0);
	Max = FVector2D(200.0, 50.0);
	Holds.Hold(7, Origin, Yaw, Min, Max);
	TestTrue(TEXT("A larger box takes over"), Min.Equals(FVector2D(-50.0, -50.0)) && Max.Equals(FVector2D(210.0, 50.0)));

	// Moved well away (a new place to lie): the box starts over.
	Holds.BeginFrame();
	Origin = FVector(2000.0, 0.0, 0.0);
	Min = FVector2D(-20.0, -10.0);
	Max = FVector2D(20.0, 10.0);
	Holds.Hold(7, Origin, Yaw, Min, Max);
	TestTrue(TEXT("A moved corpse starts a new box"),
		Min.Equals(FVector2D(-20.0, -10.0)) && Origin.Equals(FVector(2000.0, 0.0, 0.0)));

	// A corpse not held for a frame is forgotten.
	Holds.BeginFrame();
	Holds.BeginFrame();
	TestEqual(TEXT("A gone corpse's hold is dropped"), Holds.Num(), 0);

	// A corpse turned a little is measured on its own axes: its box turns onto the held axes.
	Origin = FVector(500.0, 0.0, 0.0);
	Yaw = 0.0f;
	Min = FVector2D(-1.0, -1.0);
	Max = FVector2D(1.0, 1.0);
	Holds.Hold(9, Origin, Yaw, Min, Max);
	Yaw = 0.05f;
	Min = FVector2D(0.0, -10.0);
	Max = FVector2D(100.0, 10.0);
	Holds.Hold(9, Origin, Yaw, Min, Max);
	const double Cos = FMath::Cos(0.05), Sin = FMath::Sin(0.05);
	TestTrue(TEXT("A turned frame's box is held on the held axes"),
		FMath::IsNearlyEqual(Max.X, 100.0 * Cos + 10.0 * Sin, 1e-3) &&
		FMath::IsNearlyEqual(Max.Y, 100.0 * Sin + 10.0 * Cos, 1e-3) && Yaw == 0.0f);

	// A frame whose rig is not posed yet keeps the held box and the hold itself.
	Holds.BeginFrame();
	FVector KeptOrigin(FVector::ZeroVector);
	float KeptYaw = 1.0f;
	FVector2D KeptMin(FVector2D::ZeroVector), KeptMax(FVector2D::ZeroVector);
	TestTrue(TEXT("An unposed frame keeps the held box"), Holds.Keep(9, KeptOrigin, KeptYaw, KeptMin, KeptMax) &&
		KeptOrigin.Equals(FVector(500.0, 0.0, 0.0)) && KeptYaw == 0.0f && KeptMax.Equals(Max));
	Holds.BeginFrame();
	TestEqual(TEXT("and the kept corpse is not forgotten"), Holds.Num(), 1);
	TestFalse(TEXT("A corpse never measured has nothing to keep"), Holds.Keep(11, KeptOrigin, KeptYaw, KeptMin, KeptMax));

	// An id that now names another object starts over.
	Holds.Forget(9);
	TestEqual(TEXT("A forgotten hold is gone"), Holds.Num(), 0);
	return true;
}
#endif
