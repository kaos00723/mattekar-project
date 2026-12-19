#include "AcChatTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcFindTargetDomain.h"
#include "AcFindTargetWidget.h"
#include "Kit/AcUiDropdown.h"
#include "MattekarPlayerSettings.h"

#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectIterator.h"

// #8790: Find Target's Chat Alert goes to the chat tab the player chose (find_target.md "Alerts": Chat Window 1-4 in
// retail's chat, a tab in ours), whatever that tab's filters say, and to Main Chat while it is gone or hidden.

static bool AcTabShowsLine(const UAcChatDomain& Chat, const FString& TabId, const FString& Text)
{
	const FAcLayoutChatTab* Tab = Chat.FindTab(TabId);
	if (!Tab)
	{
		return false;
	}
	for (const FAcChatLogLine& Line : Chat.GetChatLog().SelectTabLines(TabId, Tab->Filters))
	{
		if (Line.Line.Contains(Text))
		{
			return true;
		}
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetChatTabTest,
	"Mattekar.UI.FindTarget.ChatTab",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetChatTabTest::RunTest(const FString& Parameters)
{
	AcChatDragTests::FDragFixture Fixture;
	UAcChatDomain& Chat = *Fixture.Domain;
	UAcFindTargetDomain* Domain = NewObject<UAcFindTargetDomain>();
	Domain->SetChatForTesting(&Chat);

	const FString Main = Chat.GetMainChatTabId();
	const FString Combat = AcChatTabs::CombatTabId;
	const FString Added = Chat.AddTab();
	if (!TestFalse(TEXT("Main Chat is a tab"), Main.IsEmpty()) || !TestFalse(TEXT("a tab was added"), Added.IsEmpty()))
	{
		return false;
	}
	const TArray<AcFindTarget::FChatTabChoice> Choices = Domain->GetChatTabChoices();
	TestEqual(TEXT("every tab but Main Chat is offered"), Choices.Num(), Chat.GetTabs().Num() - 1);
	TestFalse(TEXT("Main Chat is not offered twice"), Choices.ContainsByPredicate(
		[&Main](const AcFindTarget::FChatTabChoice& Choice) { return Choice.TabId == Main; }));
	const int32 Serial = Domain->GetChangeSerial();
	Chat.RenameTab(Added, TEXT("Hunting"));
	TestTrue(TEXT("a renamed tab refreshes the window's list"), Domain->GetChangeSerial() > Serial);

	TestEqual(TEXT("by default alerts go to Main Chat"), Domain->ResolveAlertTab(), Main);
	Domain->AddWatchName(TEXT("Mosswart"), false);
	AcFindTarget::FOptions Options = Domain->GetOptions();
	Options.ChatTabId = Combat;
	Domain->SetOptions(Options);
	TestEqual(TEXT("the chosen tab while it is shown"), Domain->ResolveAlertTab(), Combat);

	// Combat's filters show no game line of type 0, yet the alert shows there, and only there.
	Domain->LookForTesting(0.0, {{1, TEXT("Mosswart"), FVector(0.0, 10.0, 0.0)}});
	Domain->SendAlertsForTesting(0.0);
	TestTrue(TEXT("the alert shows in the chosen tab"), AcTabShowsLine(Chat, Combat, TEXT("Target Detected: Mosswart")));
	TestFalse(TEXT("and not in Main Chat"), AcTabShowsLine(Chat, Main, TEXT("Target Detected: Mosswart")));

	// A tab in its own window that is hidden: Main Chat.
	Options.ChatTabId = Added;
	Domain->SetOptions(Options);
	if (!TestTrue(TEXT("the tab gets its own window"), Chat.DetachTab(Added, nullptr)))
	{
		return false;
	}
	UAcChatWidget* Window = Chat.FindTabWindow(Added);
	if (!TestNotNull(TEXT("its window"), Window))
	{
		return false;
	}
	Fixture.Settle(Window);
	TestEqual(TEXT("its window shown: that tab"), Domain->ResolveAlertTab(), Added);
	Window->SetVisibility(ESlateVisibility::Collapsed);
	TestEqual(TEXT("its window hidden: Main Chat"), Domain->ResolveAlertTab(), Main);
	Domain->LookForTesting(1.0, {{2, TEXT("Mosswart"), FVector(0.0, 20.0, 0.0)}});
	Domain->SendAlertsForTesting(2.0);
	TestTrue(TEXT("the hidden tab's alert shows in Main Chat"), AcTabShowsLine(Chat, Main, TEXT("Mosswart (20 m)")));
	TestFalse(TEXT("not in the hidden tab"), AcTabShowsLine(Chat, Added, TEXT("Mosswart (20 m)")));
	Window->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	TestEqual(TEXT("shown again: that tab"), Domain->ResolveAlertTab(), Added);

	// Hidden as the player hides it (Edit HUD's Hide, #8565): the frame collapses, the widget stays on the viewport.
	FAcLayoutProfileStore& Store = Fixture.Manager->GetLayoutProfiles();
	const FName WindowId = Window->GetHudPanelId();
	if (TestTrue(TEXT("the profile hides the window"), Store.SetPanelVisible(WindowId, false, 0.0)))
	{
		Window->ApplyElementLook(Store.Find(WindowId));
		TestEqual(TEXT("its element hidden: Main Chat"), Domain->ResolveAlertTab(), Main);
		Store.SetPanelVisible(WindowId, true, 0.0);
		Window->ApplyElementLook(Store.Find(WindowId));
	}

	// The tab removed: Main Chat, the choice kept for a tab of that id.
	TestTrue(TEXT("the tab is removed"), Chat.RemoveTab(Added));
	TestEqual(TEXT("a removed tab: Main Chat"), Domain->ResolveAlertTab(), Main);
	TestEqual(TEXT("the choice is kept"), Domain->GetOptions().ChatTabId, Added);
	Domain->SetChatForTesting(nullptr);
	return true;
}

// The Options tab's Chat Alert row offers Main Chat first, then the player's other tabs by name, and saves the choice.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetChatTabWindowTest,
	"Mattekar.UI.FindTarget.ChatTab.Window",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetChatTabWindowTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: the window checks are skipped"));
		return true;
	}
	AcChatDragTests::FDragFixture Fixture;
	UAcChatDomain& Chat = *Fixture.Domain;
	UMattekarPlayerSettings* Settings = UMattekarPlayerSettings::Get();
	const bool bWasEnabled = Settings->GetEnableFindTarget();
	Settings->SetEnableFindTarget(true);
	UAcFindTargetDomain* Domain = NewObject<UAcFindTargetDomain>();
	ON_SCOPE_EXIT
	{
		Domain->OnBridgeLost();
		Domain->SetChatForTesting(nullptr);
		Settings->SetEnableFindTarget(bWasEnabled);
	};
	Domain->BindForTesting(Fixture.Viewport.World, Fixture.Manager);
	Domain->SetChatForTesting(&Chat);
	const FString Added = Chat.AddTab();
	Chat.RenameTab(Added, TEXT("Hunting"));
	Domain->OpenWindow();
	Fixture.Paint();
	UAcFindTargetWidget* Window = nullptr;
	for (TObjectIterator<UAcFindTargetWidget> It; It; ++It)
	{
		if (It->GetWorld() == Fixture.Viewport.World && It->IsWindowOpen())
		{
			Window = *It;
		}
	}
	if (!TestNotNull(TEXT("the window"), Window) || !TestNotNull(TEXT("its chat tab list"), Window->GetChatTabDropdown()))
	{
		return false;
	}
	Window->ShowTab(UAcFindTargetWidget::OptionsTab);
	Window->Refresh();
	UAcUiDropdown& Dropdown = *Window->GetChatTabDropdown();
	const TArray<FAcUiDropdownOption> Offered = Dropdown.GetDropdownOptions();
	if (!TestEqual(TEXT("Main Chat and every other tab"), Offered.Num(), Chat.GetTabs().Num()))
	{
		return false;
	}
	TestEqual(TEXT("Main Chat first"), Offered[0].Label.ToString(), FString(TEXT("Main Chat")));
	TestEqual(TEXT("Main Chat is chosen by default"), Dropdown.GetSelectedKey(), Offered[0].Key);
	TestTrue(TEXT("a tab by the player's name for it"), Offered.ContainsByPredicate(
		[](const FAcUiDropdownOption& Option) { return Option.Label.ToString() == TEXT("Hunting"); }));

	TestTrue(TEXT("the player chooses Hunting"), Dropdown.SelectKey(FName(*Added)));
	TestEqual(TEXT("the choice is the tab's id"), Domain->GetOptions().ChatTabId, Added);
	TestTrue(TEXT("and back to Main Chat"), Dropdown.SelectKey(Offered[0].Key));
	TestTrue(TEXT("Main Chat is saved as no tab"), Domain->GetOptions().ChatTabId.IsEmpty());

	// A chosen tab removed: the list shows Main Chat, where its lines go, and keeps the choice.
	Dropdown.SelectKey(FName(*Added));
	Chat.RemoveTab(Added);
	Window->Refresh();
	TestEqual(TEXT("a removed tab shows as Main Chat"), Dropdown.GetSelectedKey(), Offered[0].Key);
	TestEqual(TEXT("its choice is kept"), Domain->GetOptions().ChatTabId, Added);
	return true;
}

#endif
