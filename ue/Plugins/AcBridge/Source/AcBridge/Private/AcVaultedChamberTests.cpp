#include "AcVaultedChamber.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcDungeonLightRules.h"
#include "AcNarrowPassage.h"
#include "AcWorldStreamerTypes.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcVaultedChamberTest, "Mattekar.WorldStream.EarthTunnel.Chamber.Vault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcVaultedChamberTest::RunTest(const FString&)
{
	FAcEnvCell Parts[3];
	for (int32 Index = 0; Index < 3; ++Index)
	{
		FAcEnvCell& Part = Parts[Index];
		Part.ShapeKey = 0x01030000u + Index;
		Part.Surfaces = {0x08000245, 0x08000245, 0x080004E7, 0x08000246, 0x08000034,
			0x08000245, 0x08000245, 0x08000245, 0x080004E7};
		Part.AcPos = FVector::ZeroVector;
		Part.AcRot = FQuat::Identity;
	}
	const auto Face = [&](int32 Part, int32 Slot)
	{
		FAcEnvCellPatch& Patch = Parts[Part].Patches.AddDefaulted_GetRef();
		Patch.Slot = Slot;
		Patch.Normal = FVector::UpVector;
		Patch.Distance = 0.f;
		Patch.Outline = {FVector2D(-1., -1.), FVector2D(1., -1.), FVector2D(1., 1.), FVector2D(-1., 1.)};
	};
	for (int32 Slot = 0; Slot <= 3; ++Slot) { Face(0, Slot); }
	for (int32 Slot = 5; Slot <= 7; ++Slot) { Face(1, Slot); }
	Face(2, 2);
	Face(2, 3);
	Face(2, 8);
	const auto Link = [&](int32 From, uint16 To, const FVector& Min, const FVector& Max)
	{
		FAcEnvCellPortal& Door = Parts[From].Portals.AddDefaulted_GetRef();
		Door.OtherCell = To;
		Door.bHasBounds = true;
		Door.Min = Min;
		Door.Max = Max;
	};
	constexpr double Half = 5. / 3.;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		Link(Index, Index ? 0x100 : 0x101, FVector(-3.5, -3.5, 3.002), FVector(3.5, 3.5, 3.002));
		Link(Index * 2, Index ? 0x100 : 0x102, FVector(-Half, 4.5, 0.), FVector(Half, 4.5, 3.));
	}
	Link(2, 0x103, FVector(-Half, 5., 0.), FVector(Half, 5., 3.));
	const auto Find = [&](uint16 Id) -> const FAcEnvCell* { return Id >= 0x100 && Id <= 0x102 ? &Parts[Id - 0x100] : nullptr; };
	AcVaultedChamber::FRoom Room;
	if (!TestTrue(TEXT("Fit a room with a separate lid and return"), AcVaultedChamber::Measure(Parts[0], Find, Room)))
	{
		return false;
	}
	TestTrue(TEXT("The AC +Y exit opens toward render -Y"), Room.Doors == 8 && Room.bOchre);
	AcDungeonLightRules::FRuleSet Set;
	Set.Name = TEXT("EarthTunnel");
	FString Error;
	if (!AcDungeonLightRules::Parse(TEXT(R"({"schema":"mattekar.dungeon-light-rules.v1","retail_lights_first":true,
		"rules":[{"selector":"vaulted_earth_chamber","id":"vaulted-chamber","minimum":1,"visible_lights_only":false,
		"slots":[{"id":"vault-seam","kind":"quartz_pocket","location":[0,0,0],"yaw":0,"covers_cm":820,
		"clearance":{"min":[-90,-16,-48],"max":[90,115,48]}}]}]})"), Set, Error))
	{
		AddError(Error);
		return false;
	}
	TArray<AcDungeonLightRules::FRuleRoom> Lights;
	for (const FAcEnvCell& Part : Parts)
	{
		AcDungeonLightRules::Generate(Set, Part, Find, [](const FAcEnvCell&) { return false; }, Lights);
	}
	if (!TestEqual(TEXT("One vein per room"), Lights.Num(), 1)) { return false; }
	const AcDungeonLightRules::FRuleRoom& Light = Lights[0];
	TestTrue(TEXT("The lid counts lights below and in the return"),
		Light.LightReach.Contains(0x100) && Light.LightReach.Contains(0x102));
	TestTrue(TEXT("A torch at the entrance suppresses the mineral"),
		AcPrefabLightSlots::Resolve(Light.Room, TArray<FVector>{FVector(130., -450., 195.)}, {}, false).States[0] ==
			EAcLightSlotState::Suppressed);
	Parts[2].Surfaces[8] = 0x0800017D;
	TestFalse(TEXT("A mixed return keeps the whole room native"), AcVaultedChamber::Measure(Parts[0], Find, Room));
	Parts[2].Surfaces[8] = 0x080004E7;
	Parts[1].Portals.Reset();
	TestFalse(TEXT("An unlinked cap cannot seat a light"), AcVaultedChamber::Measure(Parts[0], Find, Room));

	// Check the return against the independently generated passage ring.
	FAcEnvCell Return;
	FAcEnvCellPatch& Jamb = Return.Patches.AddDefaulted_GetRef();
	Jamb.Normal = -FVector::ForwardVector;
	Jamb.Distance = -5.f / 3.f;
	Jamb.Outline = {FVector2D(-5., 0.), FVector2D(-4.5, 0.), FVector2D(-4.5, 3.), FVector2D(-5., 3.)};
	AcNarrowPassage::FRun Run;
	Run.Ends[0] = {FVector(0., -500., 0.), FVector(500. / 3., 0., 0.), true};
	Run.Ends[1] = {FVector(0., -1000., 0.), FVector(500. / 3., 0., 0.), true};
	const TArray<FProcMeshSection> Passage = AcNarrowPassage::Build(Run, 0);
	Room.Joined = Room.Doors;
	for (const FProcMeshSection& Level : AcVaultedChamber::Build(Return, Room))
	{
		for (const FProcMeshVertex& Vertex : Passage[0].ProcVertexBuffer)
		{
			if (Vertex.Position.X < 151. || FMath::Abs(Vertex.Position.Y + 500.) > .01) { continue; }
			TestTrue(TEXT("Doorway shares the passage jamb at every LOD"),
				Level.ProcVertexBuffer.ContainsByPredicate([&](const FProcMeshVertex& Sample)
				{
					return Sample.Position.Equals(Vertex.Position, .02);
				}));
		}
	}
	return true;
}
#endif
