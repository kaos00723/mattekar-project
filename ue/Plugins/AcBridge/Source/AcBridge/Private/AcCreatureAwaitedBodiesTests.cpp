#if WITH_DEV_AUTOMATION_TESTS

#include "AcCreatureAwaitedBodies.h"
#include "Components/SkeletalMeshComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureAwaitedBodiesTest,
	"AcBridge.CreaturePilot.AwaitedBodies", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAcCreatureAwaitedBodiesTest::RunTest(const FString& Parameters)
{
	USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	Body->SetCastShadow(false);
	FAcCreatureAwaitedBodies Bodies;
	const auto IsDrawn = [Body]() { return Body->bRenderInMainPass && Body->bRenderInDepthPass; };

	TestFalse(TEXT("a body already seen never waits"), Bodies.Wait(7, *Body, false, {}, nullptr, 10.0));
	TestTrue(TEXT("and stays drawn"), IsDrawn());

	TestTrue(TEXT("a new body waits"), Bodies.Wait(7, *Body, true, {}, nullptr, 10.0));
	TestFalse(TEXT("undrawn"), Body->bRenderInMainPass || Body->bRenderInDepthPass || Body->CastShadow);
	TestTrue(TEXT("but still a visible component"), Body->IsVisible());
	FAcCreatureAwaitedBodies Other;
	TestFalse(TEXT("a second owner leaves it alone"), Other.Wait(7, *Body, true, {}, nullptr, 10.0));

	Bodies.ShowAll(nullptr);
	TestTrue(TEXT("the next tick draws it"), IsDrawn());
	TestFalse(TEXT("with its own shadow setting"), Body->CastShadow);
	TestTrue(TEXT("unless it waits on"), Bodies.Wait(7, *Body, false, {}, nullptr, 10.1));
	Bodies.ShowAll(nullptr);
	TestFalse(TEXT("the wait ends at its limit, counted from its start"),
		Bodies.Wait(7, *Body, false, {}, nullptr, 10.0 + FAcCreatureAwaitedBodies::MaxWaitSeconds));
	Bodies.ShowAll(nullptr);
	TestFalse(TEXT("and does not begin again"), Bodies.Wait(7, *Body, false, {}, nullptr, 10.3));
	TestTrue(TEXT("the original body is drawn"), IsDrawn());
	return true;
}

#endif
