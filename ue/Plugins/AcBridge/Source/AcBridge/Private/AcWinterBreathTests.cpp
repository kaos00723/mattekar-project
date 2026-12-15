#include "AcWinterBreath.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcAssetLibrary.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterBreathClimateGateTest,
	"Mattekar.Seasons.Breath.ClimateGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterBreathClimateGateTest::RunTest(const FString&)
{
	auto MakeBlock = [](uint8 FillType) -> TArray<uint8>
	{
		TArray<uint8> Types;
		Types.Init(FillType, 64);
		return Types;
	};
	auto AuthoredClimate = [](uint8 Type) -> EAcTerrainClimate
	{
		switch (Type)
		{
		case 2:
		case 15:
		case 27:
			return EAcTerrainClimate::Snow;
		case 10:
			return EAcTerrainClimate::Dust;
		case 25:
		case 26:
			return EAcTerrainClimate::Ash;
		default:
			return EAcTerrainClimate::None;
		}
	};

	// Unprotected snowy ridge (authored snow/ice) and temperate grassland town (Holtburg) both qualify.
	TestTrue(TEXT("authored snow ridge qualifies"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(15), false, AuthoredClimate));
	TestTrue(TEXT("authored ice qualifies"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(2), false, AuthoredClimate));
	TestTrue(TEXT("temperate grassland qualifies"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(1), false, AuthoredClimate));
	TestTrue(TEXT("packed dirt town qualifies"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(7), false, AuthoredClimate));

	// Coastal snowy town: water vertices are excluded from the land share.
	TArray<uint8> Coastal = MakeBlock(18); // WaterShallowSea
	for (int32 Index = 0; Index < 16; ++Index)
	{
		Coastal[Index] = 1; // Grassland shore
	}
	TestTrue(TEXT("coastal snowy shore qualifies even when mostly sea"),
		AcWinterBreath::IsSnowClimateLandblock(Coastal, false, AuthoredClimate));

	// Protected regions (desert, volcanic, warm islands, palm groves) never qualify, regardless of terrain.
	TestFalse(TEXT("protected grassland does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(1), true, AuthoredClimate));
	TestFalse(TEXT("protected snow does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(15), true, AuthoredClimate));

	// #8379 desert hillside 0x227E mix: 40 BarrenRock (0) + 24 SedimentaryRock (13).
	TArray<uint8> DesertHill = MakeBlock(0);
	for (int32 Index = 0; Index < 24; ++Index)
	{
		DesertHill[Index] = 13;
	}
	TestFalse(TEXT("protected desert hillside (0x227E) does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(DesertHill, true, AuthoredClimate));
	TestFalse(TEXT("bare desert hillside below half snow cover does not qualify even unprotected"),
		AcWinterBreath::IsSnowClimateLandblock(DesertHill, false, AuthoredClimate));

	// Unprotected non-snow biomes and pure open sea do not qualify.
	TestFalse(TEXT("yellow sand desert does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(10), false, AuthoredClimate));
	TestFalse(TEXT("volcanic ash does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(25), false, AuthoredClimate));
	TestFalse(TEXT("obsidian plain does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(6), false, AuthoredClimate));
	TestFalse(TEXT("barren rock does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(0), false, AuthoredClimate));
	TestFalse(TEXT("olthoi land does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(30), false, AuthoredClimate));
	TestFalse(TEXT("open sea does not qualify"),
		AcWinterBreath::IsSnowClimateLandblock(MakeBlock(20), false, AuthoredClimate));

	// Half-land threshold boundary: 32/64 qualifies, 31/64 does not.
	TArray<uint8> HalfSnow = MakeBlock(0);
	for (int32 Index = 0; Index < 32; ++Index)
	{
		HalfSnow[Index] = 1;
	}
	TestTrue(TEXT("half snowy land meets threshold"),
		AcWinterBreath::IsSnowClimateLandblock(HalfSnow, false, AuthoredClimate));
	HalfSnow[31] = 0; // 31/64
	TestFalse(TEXT("just under half snowy land fails threshold"),
		AcWinterBreath::IsSnowClimateLandblock(HalfSnow, false, AuthoredClimate));

	// Empty sample list fails closed.
	TestFalse(TEXT("empty terrain list fails closed"),
		AcWinterBreath::IsSnowClimateLandblock({}, false, AuthoredClimate));

	// Per-breather emission gate: Winter + outdoor cell + snow-climate landblock.
	TestTrue(TEXT("outdoor snowy ridge in Winter emits breath"),
		AcWinterBreath::ShouldEmitBreath(true, 0x78DF001Bu, true));
	TestFalse(TEXT("non-Winter never emits breath"),
		AcWinterBreath::ShouldEmitBreath(false, 0x78DF001Bu, true));
	TestFalse(TEXT("outdoor warm desert in Winter emits no breath"),
		AcWinterBreath::ShouldEmitBreath(true, 0x227E001Bu, false));
	TestFalse(TEXT("interior EnvCell in snowy town emits no breath"),
		AcWinterBreath::ShouldEmitBreath(true, 0x78DF0100u, true));
	TestFalse(TEXT("deeper interior EnvCell emits no breath"),
		AcWinterBreath::ShouldEmitBreath(true, 0xA9B40105u, true));
	TestFalse(TEXT("zero cell id emits no breath"),
		AcWinterBreath::ShouldEmitBreath(true, 0u, true));
	return true;
}

#endif
