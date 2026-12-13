#include "AcWinterBreath.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

// #7944: who breathes in Winter, where their head is, and how a puff grows and fades.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterBreathHeadTest,
	"Mattekar.Seasons.Breath.HeadPart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterBreathHeadTest::RunTest(const FString&)
{
	// A retail humanoid in its rest pose, in the human part order (head 16).
	TArray<FVector> Human;
	Human.SetNum(17);
	Human[0] = FVector(0, 0, 95);                                   // pelvis
	Human[1] = FVector(-10, 0, 92); Human[2] = FVector(-10, 0, 50);  // left thigh, shin
	Human[3] = FVector(-10, 0, 8); Human[4] = FVector(-10, -10, 2);  // left foot, toe
	Human[5] = FVector(10, 0, 92); Human[6] = FVector(10, 0, 50);    // right thigh, shin
	Human[7] = FVector(10, 0, 8); Human[8] = FVector(10, -10, 2);    // right foot, toe
	Human[9] = FVector(0, 0, 130);                                  // chest
	Human[10] = FVector(-20, 0, 145); Human[11] = FVector(-22, 0, 115); Human[12] = FVector(-24, 0, 90);  // left arm
	Human[13] = FVector(20, 0, 145); Human[14] = FVector(22, 0, 115); Human[15] = FVector(24, 0, 90);     // right arm
	Human[16] = FVector(0, 0, 160);                                 // head
	TestEqual(TEXT("a humanoid's head tops it"), AcWinterBreath::FindHeadPart(Human), 16);

	// A quadruped: the head is the part in front, above the spine, not the highest point of the back.
	const TArray<FVector> Wolf = {
		FVector(0, 20, 60),    // haunch
		FVector(0, 0, 66),     // back
		FVector(0, -40, 62),   // shoulders
		FVector(0, -62, 70),   // head
		FVector(0, 30, 82),    // raised tail above the head
		FVector(-12, -40, 10), // a foreleg
	};
	TestEqual(TEXT("a quadruped's head leads even with its tail up"), AcWinterBreath::FindHeadPart(Wolf), 3);

	TestEqual(TEXT("one part has no head"), AcWinterBreath::FindHeadPart({FVector(0, 0, 50)}), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterBreathRulesTest,
	"Mattekar.Seasons.Breath.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterBreathRulesTest::RunTest(const FString&)
{
	TestTrue(TEXT("a human breathes"), AcWinterBreath::CanBreathe(31, 0x02000001u));
	TestTrue(TEXT("unknown custom content breathes"), AcWinterBreath::CanBreathe(INDEX_NONE, 0));
	TestFalse(TEXT("an undead player with flame"), AcWinterBreath::CanBreathe(INDEX_NONE, 0x02001A9Cu));
	TestFalse(TEXT("removing the flame keeps the player breathless"), AcWinterBreath::CanBreathe(INDEX_NONE, 0x02001A9Eu));
	TestFalse(TEXT("an undead body overrides a human type"), AcWinterBreath::CanBreathe(31, 0x02001AA1u));
	TestFalse(TEXT("the undead do not"), AcWinterBreath::CanBreathe(14, 0));
	TestFalse(TEXT("nor skeletons"), AcWinterBreath::CanBreathe(30, 0x02000059u));
	TestFalse(TEXT("nor golems"), AcWinterBreath::CanBreathe(13, 0));
	TestFalse(TEXT("nor olthoi"), AcWinterBreath::CanBreathe(1, 0));

	TestTrue(TEXT("breath comes quicker on the run"),
		AcWinterBreath::BreathPeriodSeconds(600.0f) < AcWinterBreath::BreathPeriodSeconds(0.0f));

	const float Life = AcWinterBreath::PuffLifeSeconds;
	TestEqual(TEXT("a puff starts unseen"), AcWinterBreath::PuffOpacity(0.0f), 0.0f);
	TestEqual(TEXT("and ends unseen"), AcWinterBreath::PuffOpacity(Life), 0.0f);
	TestTrue(TEXT("it shows between"), AcWinterBreath::PuffOpacity(0.25f * Life) > 0.4f);
	TestTrue(TEXT("it spreads as it goes"),
		AcWinterBreath::PuffGrowth(0.0f) < AcWinterBreath::PuffGrowth(0.5f * Life) &&
		AcWinterBreath::PuffGrowth(0.5f * Life) < AcWinterBreath::PuffGrowth(Life));
	TestEqual(TEXT("to its full size"), AcWinterBreath::PuffGrowth(Life), 1.0f);
	return true;
}

#endif
