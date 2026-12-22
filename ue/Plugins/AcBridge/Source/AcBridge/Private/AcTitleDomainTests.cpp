#include "AcTitleDomain.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AcCharacterTitleCatalog.h"
#include "AcCore/AcDatNames.h"
#include "AcUiModelTestAccess.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#include <memory>

// #9041: titles are named by the DATs the session plays with, the installed catalog standing in without them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcTitleDatNamesTest,
	"Mattekar.UI.Character.TitleDatNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcTitleDatNamesTest::RunTest(const FString&)
{
	const std::shared_ptr<const AcCore::FDatNames> Before = AcCore::GetSessionDatNames();
	ON_SCOPE_EXIT { AcCore::SetSessionDatNames(Before); };
	AcCore::SetSessionDatNames(nullptr);
	const FString Installed = AcFindCharacterTitleName(1u);
	TestFalse(TEXT("The installed catalog names a retail title"), Installed.IsEmpty());
	TestTrue(TEXT("But not a server's own"), AcFindCharacterTitleName(9000u).IsEmpty());

	const std::shared_ptr<AcCore::FDatNames> Names = std::make_shared<AcCore::FDatNames>();
	Names->Titles = {{2, u"Bowyer"}, {9000, u"Destiny's Chosen"}};
	AcCore::SetSessionDatNames(Names);
	TestEqual(TEXT("The server's own title is named"), AcFindCharacterTitleName(9000u), FString(TEXT("Destiny's Chosen")));
	TestEqual(TEXT("A renamed one takes the server's name"), AcFindCharacterTitleName(2u), FString(TEXT("Bowyer")));
	TestEqual(TEXT("One the DATs lack keeps the catalog's"), AcFindCharacterTitleName(1u), Installed);

	UAcTitleDomain* Domain = FAcUiModelTestAccess::MakeTitleDomain(nullptr);
	FAcUiModelTestAccess::SetTitles(*Domain->GetModel(), 9000, {});
	TestEqual(TEXT("A displayed title needn't be an earned one"), Domain->GetModel()->GetCurrentTitleName(),
		FString(TEXT("Destiny's Chosen")));
	FAcUiModelTestAccess::SetTitles(*Domain->GetModel(), 0, {});
	TestTrue(TEXT("No title has no name"), Domain->GetModel()->GetCurrentTitleName().IsEmpty());
	return true;
}
#endif
