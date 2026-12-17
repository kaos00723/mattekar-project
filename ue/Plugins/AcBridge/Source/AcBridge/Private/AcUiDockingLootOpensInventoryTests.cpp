#include "AcUiWindowManager.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcUiDockingTestFixture.h"

// #8672: Settings > Interface's Open Inventory When Looting, on by default. Off, a corpse or chest opens the loot
// window alone: docking leaves the Inventory closed, and the window stays undocked until the player opens the
// Inventory, when it docks again. Another opener (a vendor) still opens the Inventory.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcUiDockingLootOpensInventoryOptionTest,
	"Mattekar.UI.WindowManager.Docking.LootOpensInventoryOption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcUiDockingLootOpensInventoryOptionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcUiDockingRuntimeTests;
	{
		FDockFixture Fixture;
		if (!Fixture.Open(*this))
		{
			return false;
		}
		Fixture.WindowManager->SetOpenInventoryWhenLootingForTesting(false);
		Fixture.OpenChest();
		Fixture.Settle();
		TestTrue(TEXT("off: the chest opens the loot window"), Fixture.Tray->IsVisible());
		TestFalse(TEXT("off: the Inventory stays closed"), Fixture.Inventory->IsVisible());
		TestEqual(TEXT("off: docking ran no open hook"), Fixture.HostOpens, 0);
		TestFalse(TEXT("off: the loot window is not docked"), Fixture.Dock(GTray).bDocked);
		TestEqual(TEXT("off: it takes the first free cascade step, not its authored corner"),
			Fixture.Tray->GetDefaultPlacementStep(), 0);
		const FBox2D Alone = Fixture.TrayRect();
		TestTrue(FString::Printf(TEXT("off: placed on screen at %s"), *Describe(Alone)),
			Alone.Min.X >= 0.0 && Alone.Min.Y >= 0.0 && Alone.Max.X <= GView.X && Alone.Max.Y <= GView.Y);

		Fixture.Domain->ToggleInventory();
		Fixture.Settle();
		TestTrue(TEXT("the player opens the Inventory"), Fixture.Inventory->IsVisible());
		TestTrue(TEXT("and the loot window docks beside it"), Fixture.Dock(GTray).bDocked);
		Fixture.CloseChest();
		Fixture.Settle();
		TestTrue(TEXT("the chest closing leaves the player's Inventory open"), Fixture.Inventory->IsVisible());
	}
	{
		FDockFixture Fixture;
		if (!Fixture.Open(*this))
		{
			return false;
		}
		Fixture.WindowManager->SetOpenInventoryWhenLootingForTesting(false);
		Fixture.OpenVendor();
		Fixture.Settle();
		TestEqual(TEXT("off: a vendor still opens the Inventory"), Fixture.HostOpens, 1);
	}
	{
		FDockFixture Fixture;
		if (!Fixture.Open(*this))
		{
			return false;
		}
		Fixture.WindowManager->SetOpenInventoryWhenLootingForTesting(true);
		Fixture.OpenChest();
		Fixture.Settle();
		TestEqual(TEXT("on: the chest opens the Inventory"), Fixture.HostOpens, 1);
		TestTrue(TEXT("on: the loot window docks beside it"), Fixture.Inventory->IsVisible() && Fixture.Dock(GTray).bDocked);
	}
	return true;
}

#endif
