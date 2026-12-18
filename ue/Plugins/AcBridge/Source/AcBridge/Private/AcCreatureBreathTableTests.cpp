#include "AcCreatureBreathTable.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureBreathTableTest,
	"AcBridge.CreatureEffects.BreathTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCreatureBreathTableTest::RunTest(const FString& Parameters)
{
	// Shipped table loads cleanly and claims the green-acid BreatheAcid scripts while excluding red blood sprays.
	const FAcCreatureBreathTable& Shipped = FAcCreatureBreathTable::Shipped();
	TestTrue(TEXT("shipped creature breath table has at least one look"), Shipped.GetLookCount() >= 1);

	const FAcCreatureBreathClaim Eviscerator = Shipped.Classify(0x33000C10u);
	TestTrue(TEXT("Olthoi Eviscerator BreatheAcid is claimed"), Eviscerator.IsClaimed());
	TestEqual(TEXT("Eviscerator mouth emitter is 0x320001F3"), Eviscerator.MouthEmitterInfoId, 0x320001F3u);
	TestTrue(TEXT("Eviscerator carries an explicit mouth offset"), Eviscerator.bHasMouthOffset);
	TestTrue(TEXT("Olthoi Worker/Soldier BreatheAcid is claimed"), Shipped.Classify(0x33000230u).IsClaimed());
	TestTrue(TEXT("Olthoi Matron/Queen BreatheAcid is claimed with larger scale"),
		Shipped.Classify(0x33000BB4u).IsClaimed() && Shipped.Classify(0x33000BB4u).Scale > 1.2f);
	TestTrue(TEXT("Olthoi Piercer +X BreatheAcid is claimed"),
		Shipped.Classify(0x33000DBEu).IsClaimed() && Shipped.Classify(0x33000DBEu).LocalDirectionAc.X > 0.5);
	const FAcCreatureBreathClaim Gromnie = Shipped.Classify(0x33000224u);
	TestTrue(TEXT("Acid Gromnie BreatheAcid is claimed with mouth offset"),
		Gromnie.IsClaimed() && Gromnie.bHasMouthOffset);
	TestFalse(TEXT("Mukkir Aspect of Grael blood spray is excluded"), Shipped.Classify(0x33001027u).IsClaimed());
	TestFalse(TEXT("Blood Curse Rat blood spray is excluded"), Shipped.Classify(0x33001165u).IsClaimed());
	TestFalse(TEXT("script 0 is unclaimed"), Shipped.Classify(0u).IsClaimed());

	// Validation rejects duplicate scripts, zero direction, out-of-range mouth_offset, and bad schemas.
	FAcCreatureBreathTable Table;
	FString Error;
	TestFalse(TEXT("wrong schema is refused"),
		Table.LoadFromString(TEXT("{\"schema\":\"wrong\",\"looks\":[]}"), Error));
	TestFalse(TEXT("out-of-range mouth_offset is refused"),
		Table.LoadFromString(TEXT("{\"schema\":\"mattekar.creature-breaths.v1\",\"looks\":[{\"name\":\"acidspit\","
			"\"system\":\"/Game/A.A\",\"tint\":\"#8AE024\",\"duration_s\":2.0,"
			"\"scripts\":{\"0x33000C10\":{\"mouth_emitter\":\"0x320001F3\",\"direction\":[0,-1,0],"
			"\"mouth_offset\":[0,-9,0],\"scale\":1,\"range_cm\":200}}}]}"), Error));
	TestFalse(TEXT("zero direction is refused"),
		Table.LoadFromString(TEXT("{\"schema\":\"mattekar.creature-breaths.v1\",\"looks\":[{\"name\":\"acidspit\","
			"\"system\":\"/Game/A.A\",\"tint\":\"#8AE024\",\"duration_s\":2.0,"
			"\"scripts\":{\"0x33000C10\":{\"mouth_emitter\":\"0x320001F3\",\"direction\":[0,0,0],\"scale\":1,\"range_cm\":200}}}]}"),
			Error));
	TestFalse(TEXT("duplicate script across looks is refused"),
		Table.LoadFromString(TEXT("{\"schema\":\"mattekar.creature-breaths.v1\",\"looks\":["
			"{\"name\":\"one\",\"system\":\"/Game/A.A\",\"tint\":\"#8AE024\",\"duration_s\":2.0,"
			"\"scripts\":{\"0x33000C10\":{\"mouth_emitter\":\"0x320001F3\",\"direction\":[0,-1,0],\"scale\":1,\"range_cm\":200}}},"
			"{\"name\":\"two\",\"system\":\"/Game/B.B\",\"tint\":\"#8AE024\",\"duration_s\":2.0,"
			"\"scripts\":{\"0x33000C10\":{\"mouth_emitter\":\"0x320001F3\",\"direction\":[0,-1,0],\"scale\":1,\"range_cm\":200}}}]}"),
			Error));
	return true;
}

#endif
