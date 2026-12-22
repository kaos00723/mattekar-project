#include "AcNativeActorExamine.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeReaderUiEvents.h"
#include "AcCore/AcDatNames.h"
#include "AcItemTooltipText.h"
#include "AcNativeUiEvent.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

static FString FindActorExamineValue(const FAcUiAppraisalEvent& Event, uint8 Kind, const TCHAR* Label = TEXT(""))
{
	const FAcUiExamineTextEntry* Entry = Event.Examine.FindByPredicate([Kind, Label](const FAcUiExamineTextEntry& Candidate)
	{
		return Candidate.Kind == Kind && Candidate.Label == Label;
	});
	return Entry ? Entry->Value : FString();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeActorExamineTest, "Mattekar.UI.TargetHud.NativeActorExamine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeActorExamineTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FAcNativeAppraisal Actor;
	Actor.Name = TEXT("+Fixture");
	Actor.AllegianceRankTitle = TEXT("Jinin");
	Actor.ItemType = 0x10u;
	Actor.DescriptionFlags = 0x2000000u;
	Actor.Profile.Creature.emplace();
	Actor.Profile.WireSuccess = 1;
	Actor.Profile.WireMask = 0x4000;
	Actor.Profile.Integers.Entries = {{30, 1}, {261, 14}, {307, 5}, {308, 3}, {316, 11}};
	Actor.Profile.Strings.Entries[47].Text = "Cragstone";
	Actor.Profile.BaseArmor = {0, 240, 240, 240, 0, 0, 240, 0, 370};

	FAcUiAppraisalEvent Character;
	AcProjectNativeActorExamine(Actor, 0, Character);
	TestTrue(TEXT("The profession ID selects the character page"), Character.bCharacterTitle);
	TestTrue(TEXT("The native event publishes its examine text"), (Character.Flags & AC_APPRAISAL_HAS_EXAMINE_TEXT) != 0);
	TestEqual(TEXT("An available rank title prefixes the name"), FindActorExamineValue(Character, AC_UI_EXAMINE_TITLE),
		FString(TEXT("Jinin +Fixture")));
	TestEqual(TEXT("The installed catalog names the title ID"), FindActorExamineValue(Character, AC_UI_EXAMINE_PROFESSION),
		FString(TEXT("Wayfarer")));
	TestEqual(TEXT("Player-killer status comes from the public flags"), FindActorExamineValue(Character, AC_UI_EXAMINE_PK_STATUS),
		FString(TEXT("Player Killer Lite")));
	TestEqual(TEXT("A sworn character shows the allegiance name"), FindActorExamineValue(Character, AC_UI_EXAMINE_ALLEGIANCE),
		FString(TEXT("Cragstone")));
	TestEqual(TEXT("The head, chest and groin are grouped in wire order"),
		FindActorExamineValue(Character, AC_UI_EXAMINE_LINE, TEXT("Head/Chest/Groin")), FString(TEXT("AL: 0/240/240")));
	TestEqual(TEXT("The last armor row keeps its real zero"),
		FindActorExamineValue(Character, AC_UI_EXAMINE_LINE, TEXT("Thigh/Shin/Foot")), FString(TEXT("AL: 240/0/370")));
	TestEqual(TEXT("The damage rating has the stock wording"),
		FindActorExamineValue(Character, AC_UI_EXAMINE_LINE, TEXT("Dmg/CritDmg")), FString(TEXT("Rating: 5/0")));
	TestTrue(TEXT("The resistance pair has its own row"), Character.Examine.ContainsByPredicate([](const FAcUiExamineTextEntry& Entry)
	{
		return Entry.Kind == AC_UI_EXAMINE_LINE && Entry.Label == TEXT("Dmg/CritDmg") && Entry.Value == TEXT("Resist: 3/11");
	}));
	TestTrue(TEXT("No society means no Society row"),
		FindActorExamineValue(Character, AC_UI_EXAMINE_LINE, TEXT("Society:")).IsEmpty());

	// #8978: retail's Society row, first of the misc rows, toned by the viewer's own membership.
	Actor.Profile.Integers.Entries[281] = 2;
	Actor.Profile.Integers.Entries[288] = 150;
	const auto SocietyRow = [&Actor](int32 Viewer)
	{
		FAcUiAppraisalEvent Event;
		AcProjectNativeActorExamine(Actor, Viewer, Event);
		const FAcUiExamineTextEntry* Row = Event.Examine.FindByPredicate([](const FAcUiExamineTextEntry& Entry)
		{
			return Entry.Kind == AC_UI_EXAMINE_LINE && Entry.Label == TEXT("Society:");
		});
		const bool bFirstLine = Row && Row == Event.Examine.FindByPredicate([](const FAcUiExamineTextEntry& Entry)
		{
			return Entry.Kind == AC_UI_EXAMINE_LINE;
		});
		return TTuple<FString, uint8, bool>(Row ? Row->Value : FString(), Row ? Row->Tone : 0xFF, bFirstLine);
	};
	const TTuple<FString, uint8, bool> Unaffiliated = SocietyRow(0);
	TestEqual(TEXT("The Society row names the society and rank"), Unaffiliated.Get<0>(), FString(TEXT("Eldrytch Web ~ Adept")));
	TestEqual(TEXT("An unaffiliated viewer sees it plain"), Unaffiliated.Get<1>(), static_cast<uint8>(AC_UI_EXAMINE_TONE_PLAIN));
	TestTrue(TEXT("It is the first misc row"), Unaffiliated.Get<2>());
	TestEqual(TEXT("A fellow member sees it as their own"), SocietyRow(2).Get<1>(),
		static_cast<uint8>(AC_UI_EXAMINE_TONE_OWN_SOCIETY));
	TestEqual(TEXT("A rival sees it as a rival"), SocietyRow(4).Get<1>(), static_cast<uint8>(AC_UI_EXAMINE_TONE_RIVAL_SOCIETY));
	Actor.Profile.Integers.Entries[288] = 0;
	TestEqual(TEXT("Outside retail's bands the society stands alone"), SocietyRow(0).Get<0>(), FString(TEXT("Eldrytch Web")));
	Actor.Profile.Integers.Entries.erase(281);
	Actor.Profile.Integers.Entries.erase(288);

	Actor.Profile.Integers.Entries.erase(261);
	Actor.Profile.Strings.Entries[5].Text = "Herald";
	Actor.Profile.Strings.Entries[52].Text = "Item Title";
	Actor.Profile.WireMask = 0;
	Actor.AllegianceRankTitle.Reset();
	FAcUiAppraisalEvent Npc;
	AcProjectNativeActorExamine(Actor, 0, Npc);
	TestTrue(TEXT("An NPC's profession also selects the character page"), Npc.bCharacterTitle);
	TestEqual(TEXT("The NPC uses its own profession"), FindActorExamineValue(Npc, AC_UI_EXAMINE_PROFESSION),
		FString(TEXT("Herald")));
	TestTrue(TEXT("Without a rank title the character headline falls back to the name"),
		FindActorExamineValue(Npc, AC_UI_EXAMINE_TITLE).IsEmpty());
	TestTrue(TEXT("No armor block means no armor row"),
		FindActorExamineValue(Npc, AC_UI_EXAMINE_LINE, TEXT("Head/Chest/Groin")).IsEmpty());

	Actor.Profile.Strings.Entries.erase(5);
	Actor.Profile.Integers.Entries[2] = 13;
	Actor.Profile.WireSuccess = 0;
	FAcUiAppraisalEvent FailedCreature;
	AcProjectNativeActorExamine(Actor, 0, FailedCreature);
	TestFalse(TEXT("A Golem uses the creature page"), FailedCreature.bCharacterTitle);
	TestEqual(TEXT("Failure still names the observed species"), FindActorExamineValue(FailedCreature, AC_UI_EXAMINE_SPECIES),
		FString(TEXT("Golem")));
	TestEqual(TEXT("Failure supplies no character or rating entries"), FailedCreature.Examine.Num(), 1);

	// #9044: every species is named, a server's own from its DATs.
	const auto Species = [&Actor](int32 CreatureType)
	{
		Actor.Profile.Integers.Entries[2] = CreatureType;
		FAcUiAppraisalEvent Event;
		AcProjectNativeActorExamine(Actor, 0, Event);
		return FindActorExamineValue(Event, AC_UI_EXAMINE_SPECIES);
	};
	TestEqual(TEXT("A Drudge is named"), Species(3), FString(TEXT("Drudge")));
	TestTrue(TEXT("A type no table has is not"), Species(102).IsEmpty());
	const std::shared_ptr<const AcCore::FDatNames> Before = AcCore::GetSessionDatNames();
	ON_SCOPE_EXIT { AcCore::SetSessionDatNames(Before); };
	std::shared_ptr<AcCore::FDatNames> Names = std::make_shared<AcCore::FDatNames>();
	Names->CreatureTypes = {{3, "Drudge"}, {102, "Frost Giant"}};
	Names->Heritages = {{2, "Gharundim"}, {5, "Shadowbound"}, {14, "Dericost"}};
	AcCore::SetSessionDatNames(Names);
	TestEqual(TEXT("The server's own species is named"), Species(102), FString(TEXT("Frost Giant")));
	TestEqual(TEXT("So is its own heritage"), AcItemTooltipText::HeritageName(14).ToString(), FString(TEXT("Dericost")));
	TestEqual(TEXT("Retail names Umbraen itself"), AcItemTooltipText::HeritageName(5).ToString(), FString(TEXT("Umbraen")));
	TestEqual(TEXT("A name spelled plainer keeps ours"), AcItemTooltipText::HeritageName(2).ToString(),
		FString(TEXT("Gharu'ndim")));
	return true;
}

#endif
