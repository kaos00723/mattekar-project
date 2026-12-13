#include "AcVegetationWindDomain.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcVegetationWindShelterTest, "Mattekar.Biome.VegetationWind.ShelteredWorldArt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAcVegetationWindShelterTest::RunTest(const FString&)
{
	// #3679: the flowering plant in a Sho Arcanum vase is retail setup 0x020007A2, drawn as this bush.
	UStaticMesh* Bush = LoadObject<UStaticMesh>(nullptr, TEXT(
		"/Game/Mattekar/Rendition/WorldArt/TemperateCorner/temperate-low-bush/StaticMeshes/temperate-low-bush.temperate-low-bush"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("World-art bush"), Bush) || !TestNotNull(TEXT("Engine cube"), Cube))
	{
		return false;
	}
	UAcVegetationWindDomain* Wind = NewObject<UAcVegetationWindDomain>(GetTransientPackage());
	const auto Place = [](UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(GetTransientPackage());
		Component->SetStaticMesh(Mesh);
		return Component;
	};

	UStaticMeshComponent* Indoor = Place(Bush);
	Wind->AddWorldArt(*Indoor, true);
	TestFalse(TEXT("A sheltered copy does not sway"), Indoor->bEvaluateWorldPositionOffset);

	UStaticMeshComponent* Outdoor = Place(Bush);
	Wind->AddWorldArt(*Outdoor, false);
	TestTrue(TEXT("An exposed copy keeps its sway"), Outdoor->bEvaluateWorldPositionOffset);

	UStaticMeshComponent* Enclosed = Place(Bush);
	Wind->AddWorldArt(*Enclosed, true);
	Wind->AddEnclosedWorldArt(*Enclosed);
	TestTrue(TEXT("A copy in an enclosed cell sways in the dungeon breeze"), Enclosed->bEvaluateWorldPositionOffset);
	TestTrue(TEXT("Its small sway keeps its shadow cached"),
		Enclosed->ShadowCacheInvalidationBehavior == EShadowCacheInvalidationBehavior::Rigid);

	UStaticMeshComponent* EnclosedOther = Place(Cube);
	Wind->AddEnclosedWorldArt(*EnclosedOther);
	TestTrue(TEXT("The breeze leaves meshes that are not world art alone"),
		EnclosedOther->ShadowCacheInvalidationBehavior != EShadowCacheInvalidationBehavior::Rigid);

	UStaticMeshComponent* Other = Place(Cube);
	Wind->AddWorldArt(*Other, true);
	TestTrue(TEXT("Shelter leaves meshes that are not world art alone"), Other->bEvaluateWorldPositionOffset);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcVegetationWindSeasonShadowRefreshTest,
	"Mattekar.Biome.VegetationWind.SeasonShadowRefreshSpreads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAcVegetationWindSeasonShadowRefreshTest::RunTest(const FString&)
{
	// #8049: a settled season refreshes one slice a tick for one sweep, never every caster in one frame.
	AcVegetationWind::FSeasonShadowRefresh Refresh;
	const auto CountRefreshes = [&Refresh](float Weight, int32 Ticks)
	{
		int32 Count = 0;
		for (int32 Tick = 0; Tick < Ticks; ++Tick)
		{
			Count += Refresh.Advance(Weight) ? 1 : 0;
		}
		return Count;
	};
	TestEqual(TEXT("a steady season refreshes nothing"), CountRefreshes(0.0f, 100), 0);
	TestTrue(TEXT("each easing tick refreshes its slice"), Refresh.Advance(0.25f) && Refresh.Advance(0.5f));
	TestEqual(TEXT("settling at 1 refreshes for exactly one sweep"), CountRefreshes(1.0f, 100),
		static_cast<int32>(AcVegetationWind::ShadowRefreshSlices));
	TestEqual(TEXT("snapping from Winter to Spring also sweeps once"), CountRefreshes(-1.0f, 100),
		static_cast<int32>(AcVegetationWind::ShadowRefreshSlices));
	TestTrue(TEXT("the first easing tick out of Spring refreshes"), Refresh.Advance(-0.75f));
	TestFalse(TEXT("holding a partial crown needs no extra sweep"), Refresh.Advance(-0.75f));
	TestEqual(TEXT("a snap back to 0 also sweeps once"), CountRefreshes(0.0f, 100),
		static_cast<int32>(AcVegetationWind::ShadowRefreshSlices));
	Refresh.Advance(1.0f);
	TestTrue(TEXT("easing again mid-sweep refreshes that tick"), Refresh.Advance(0.9f));
	TestFalse(TEXT("and ends the sweep while the weight holds"), Refresh.Advance(0.9f));
	return true;
}
#endif
