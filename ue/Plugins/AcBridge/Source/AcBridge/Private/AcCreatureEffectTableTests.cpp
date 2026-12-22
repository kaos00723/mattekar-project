#include "AcCreatureEffectTable.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureEffectTableTest,
	"AcBridge.SpellEffects.CreatureEffectTable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCreatureEffectTableTest::RunTest(const FString& Parameters)
{
	// The Dreamslayer's dream-fire, and the Virindi glints dropped: one emitter id serves two setups' looks.
	const FString Json = TEXT(R"({
		"schema": "mattekar.creature-effects.v1",
		"looks": [
			{"name": "virindiglints", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60,
			 "setups": {"0x020009F6": ["0x320005C1", "0x320005C5"]}},
			{"name": "virindidreamfire", "system": "/Game/Fx/NS_Dream.NS_Dream", "tint": "#3C5CFF", "height_cm": 210, "radius_cm": 60,
			 "setups": {"0x02001A8B": ["0x320005C1", "0x32000A12"]}}
		]})");
	FAcCreatureEffectTable Table;
	FString Error;
	if (!TestTrue(TEXT("a well-formed table loads"), Table.LoadFromString(Json, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("an emitter belongs to its setup's look"), Table.Classify(0x02001A8Bu, 0x32000A12u), 1);
	TestEqual(TEXT("the same emitter on another setup is that setup's look"), Table.Classify(0x020009F6u, 0x320005C1u), 0);
	TestEqual(TEXT("an emitter no setup lists stays retail"), Table.Classify(0x02001A8Bu, 0x320005C5u),
		static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("a setup no look names stays retail"), Table.Classify(0x02000041u, 0x320005C1u),
		static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("an empty system hides only"), Table.GetLook(0)->IsHideOnly());
	TestFalse(TEXT("a system draws"), Table.GetLook(1)->IsHideOnly());
	TestTrue(TEXT("in its tint, linear"), Table.GetLook(1)->Tint.Equals(FLinearColor(FColor::FromHex(TEXT("#3C5CFF")))));
	TestTrue(TEXT("sized to its creature"), Table.GetLook(1)->HeightCm == 210.0f && Table.GetLook(1)->RadiusCm == 60.0f);

	// Pilot-scoped looks only match objects presenting that payload, leaving sibling variants on the same Setup retail.
	const FString PilotJson = TEXT(R"({
		"schema": "mattekar.creature-effects.v1",
		"looks": [
			{"name": "diamondgolem", "pilot": "golem-diamond", "system": "/Game/Fx/NS_Diamond.NS_Diamond",
			 "tint": "#E8F6FF", "height_cm": 300, "radius_cm": 95,
			 "setups": {"0x020007D7": ["0x3200048C", "0x32000481"]}},
			{"name": "icegolem", "pilot": "golem-ice", "system": "/Game/Fx/NS_Ice.NS_Ice",
			 "tint": "#A8E0FF", "height_cm": 300, "radius_cm": 95,
			 "setups": {"0x020007D7": ["0x3200048C"]}}
		]})");
	FAcCreatureEffectTable PilotTable;
	if (!TestTrue(TEXT("pilot-scoped table loads"), PilotTable.LoadFromString(PilotJson, Error)))
	{
		AddError(Error);
		return false;
	}
	TestTrue(TEXT("setup marks pilot-scoped"), PilotTable.HasPilotScopedLooks(0x020007D7u));
	TestEqual(TEXT("unmatched Local variant stays retail"),
		PilotTable.Classify(0x020007D7u, 0x3200048Cu), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("diamond pilot matches diamond look"),
		PilotTable.Classify(0x020007D7u, 0x3200048Cu, TEXT("golem-diamond")), 0);
	TestEqual(TEXT("ice pilot matches ice look on the same emitter"),
		PilotTable.Classify(0x020007D7u, 0x3200048Cu, TEXT("golem-ice")), 1);
	TestFalse(TEXT("unmatched setup does not claim corpse"), PilotTable.ClaimsSetup(0x020007D7u));
	TestTrue(TEXT("matched pilot claims setup"), PilotTable.ClaimsSetup(0x020007D7u, TEXT("golem-diamond")));

	const TCHAR* Refused[] = {
		// One setup and emitter in two looks.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x02000001": ["0x32000001"]}},
			{"name": "b", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x02000001": ["0x32000001"]}}]})"),
		// Same setup, emitter and pilot claimed twice.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "pilot": "golem-diamond", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x020007D7": ["0x3200048C"]}},
			{"name": "b", "pilot": "golem-diamond", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x020007D7": ["0x3200048C"]}}]})"),
		// Duplicate emitter listed twice within the same look.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "pilot": "golem-diamond", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x020007D7": ["0x3200048C", "0x3200048C"]}}]})"),
		// Empty pilot string.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "pilot": "", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x020007D7": ["0x3200048C"]}}]})"),
		// Not a setup id.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x01000001": ["0x32000001"]}}]})"),
		// Not an emitter id.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "system": "", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x02000001": ["0x33000001"]}}]})"),
		// A system outside /Game.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "system": "NS_A", "tint": "#FFFFFF", "height_cm": 210, "radius_cm": 60, "setups": {"0x02000001": ["0x32000001"]}}]})"),
		// No creature size.
		TEXT(R"({"schema": "mattekar.creature-effects.v1", "looks": [
			{"name": "a", "system": "", "tint": "#FFFFFF", "setups": {"0x02000001": ["0x32000001"]}}]})"),
		// Another table's schema.
		TEXT(R"({"schema": "mattekar.spell-auras.v1", "looks": []})"),
	};
	for (const TCHAR* Bad : Refused)
	{
		FAcCreatureEffectTable Rejected;
		TestFalse(TEXT("a malformed table is refused"), Rejected.LoadFromString(Bad, Error));
		TestEqual(TEXT("and left empty"), Rejected.GetLookCount(), 0);
	}
	return true;
}
#endif
