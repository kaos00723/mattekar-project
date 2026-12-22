#include "AcHangingFacing.h"

#include "AcDungeonAmbientChannels.h"
#include "AcEnvCellPatch.h"
#include "Engine/StaticMesh.h"

namespace AcHangingFacing
{
// Only the Academy hide has a reversible design and a deep forward offset.
// Turning a painted pennon or standard would mirror the picture seen in Classic.
static constexpr uint32 AcademyHide = 0x02000186;

static bool ShouldTurn(const FAcScenePlacement& Placement, const FAcEnvCell& Cell)
{
	if (Placement.ModelId != AcademyHide)
	{
		return false;
	}

	// Both frames are landblock-local, before any rebasing or room dressing.
	// AC mirrors Unreal Y. Patch normals point into the room.
	const FVector Pivot = Cell.AcRot.UnrotateVector(Placement.AcPos - Cell.AcPos);
	const FVector Facing = Cell.AcRot.UnrotateVector(Placement.AcRot.RotateVector(-FVector::RightVector));
	bool bWallInFront = false;
	for (const FAcEnvCellPatch& Patch : Cell.Patches)
	{
		if (FMath::Abs(Patch.Normal.Z) > 0.001)
		{
			continue;
		}
		const double Alignment = FVector::DotProduct(Facing, Patch.Normal);
		const double Gap = FVector::DotProduct(Pivot, Patch.Normal) - Patch.Distance;
		// A mount sits within 40 cm of its wall. Allow 1 cm of embed at a flush pivot.
		if (FMath::Abs(Alignment) < 0.95 || Gap < -0.01 || Gap > 0.4 ||
			!AcEnvCellPatch::OnMountingFace(Patch, Pivot))
		{
			continue;
		}
		if (Alignment > 0.0)
		{
			// Already backed, including a narrow space with walls on both sides.
			return false;
		}
		bWallInFront = true;
	}
	return bWallInFront;
}

FQuat PresentationRotation(const FAcScenePlacement& Placement, const FAcEnvCell* Cell, const UStaticMesh& Mesh)
{
	if (Cell && ShouldTurn(Placement, *Cell) && AcDungeonAmbientChannels::IsAuthoredArt(Mesh))
	{
		return Placement.AcRot * FQuat(0.0, 0.0, 1.0, 0.0);
	}
	return Placement.AcRot;
}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHangingFacingTest,
	"Mattekar.Rendering.Presentation.WallHangingFacing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHangingFacingTest::RunTest(const FString& Parameters)
{
	using namespace AcHangingFacing;
	FAcEnvCell Room;
	Room.AcPos = FVector(20.0, -40.0, 0.0);
	Room.AcRot = FQuat(FVector::UpVector, UE_HALF_PI);
	FAcScenePlacement Hanging;
	Hanging.ModelId = AcademyHide;
	Hanging.AcRot = Room.AcRot;
	Hanging.AcPos = Room.AcPos + Room.AcRot.RotateVector(FVector(0.0, 0.0, 1.2));
	FAcEnvCellPatch Wall;
	Wall.Normal = FVector::RightVector;
	Wall.Distance = -0.18f;
	Wall.Outline = {{-2.0, 0.0}, {2.0, 0.0}, {2.0, 3.0}, {-2.0, 3.0}};
	TestFalse(TEXT("No wall leaves the hanging alone"), ShouldTurn(Hanging, Room));
	Room.Patches.Add(Wall);
	TestTrue(TEXT("Wall in front turns the hanging"), ShouldTurn(Hanging, Room));
	Hanging.ModelId = 0x0100061D;
	TestFalse(TEXT("A painted pennon keeps its layout"), ShouldTurn(Hanging, Room));
	Hanging.ModelId = AcademyHide;
	Hanging.AcRot = Room.AcRot * FQuat(FVector::UpVector, UE_PI);
	TestFalse(TEXT("Wall behind keeps the authored facing"), ShouldTurn(Hanging, Room));
	Hanging.AcRot = Room.AcRot;
	Wall.Normal *= -1.0;
	Room.Patches.Add(Wall);
	TestFalse(TEXT("Walls on both sides are ambiguous"), ShouldTurn(Hanging, Room));
	Room.Patches.Pop();
	Room.Patches[0].Distance = -0.41f;
	TestFalse(TEXT("A distant wall cannot turn a hanging"), ShouldTurn(Hanging, Room));
	Room.Patches[0].Distance = -0.18f;
	Hanging.AcPos += Room.AcRot.RotateVector(FVector(3.0, 0.0, 0.0));
	TestFalse(TEXT("An adjacent face cannot back an opening"), ShouldTurn(Hanging, Room));
	return true;
}
#endif
