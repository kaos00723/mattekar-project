#include "AcBridgeInput.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcBridgeInputPreprocessor.h"
#include "AcBridgeInputTestAccess.h"
#include "AcHudLayoutTestViewport.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

// #9172: a mouse-look leaves the cursor as if the mouse had never moved, however the look ends.

namespace AcLookCursorHoldTests
{
	/** A desktop cursor the test owns. */
	struct FDesktop
	{
		FIntPoint Cursor{FIntPoint::ZeroValue};
		bool bLocked = false;
		bool bFocused = true;
		int32 Placed = 0;

		FAcLookCursorHold::FCalls MakeCalls()
		{
			FAcLookCursorHold::FCalls Calls;
			Calls.ReadCursor = [this] { return Cursor; };
			Calls.PlaceCursor = [this](const FIntPoint& Position)
			{
				Cursor = Position;
				++Placed;
			};
			Calls.Lock = [this]
			{
				bLocked = bFocused;
				return bFocused;
			};
			Calls.Unlock = [this] { bLocked = false; };
			Calls.HasFocus = [this] { return bFocused; };
			return Calls;
		}
	};

	FPointerEvent RightButtonAt(const FIntPoint& Screen, bool bDown)
	{
		TSet<FKey> Held;
		if (bDown)
		{
			Held.Add(EKeys::RightMouseButton);
		}
		return FPointerEvent(0, FVector2D(Screen), FVector2D(Screen), Held, EKeys::RightMouseButton, 0.0f,
			FModifierKeysState());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLookCursorHoldRulesTest,
	"Mattekar.Input.LookCursor.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLookCursorHoldRulesTest::RunTest(const FString&)
{
	using namespace AcLookCursorHoldTests;
	const FIntPoint Press(-1200, 340); // a window on a monitor left of the primary one
	FDesktop Desktop;
	const FAcLookCursorHold::FCalls Calls = Desktop.MakeCalls();
	FAcLookCursorHold Hold;

	Desktop.Cursor = FIntPoint(-1190, 338); // the mouse moved on before the press was handled
	Hold.Begin(Calls, Press);
	TestTrue(TEXT("a look keeps the cursor in the window"), Desktop.bLocked);
	Hold.Begin(Calls, FIntPoint(5, 5));
	Desktop.Cursor = FIntPoint(-1, 340);
	Hold.End(Calls);
	TestFalse(TEXT("its end lets the cursor go"), Desktop.bLocked);
	TestEqual(TEXT("and puts it back at the look's first press"), Desktop.Cursor, Press);
	Desktop.Cursor = FIntPoint(7, 7);
	Hold.End(Calls);
	TestEqual(TEXT("a second end moves nothing"), Desktop.Cursor, FIntPoint(7, 7));

	Desktop.Placed = 0;
	Desktop.Cursor = Press;
	Hold.Begin(Calls, Press);
	Hold.End(Calls);
	TestEqual(TEXT("a click does not move the cursor"), Desktop.Placed, 0);

	Hold.Begin(Calls, Press);
	Desktop.Cursor = FIntPoint(900, 900);
	Desktop.bFocused = false;
	Hold.End(Calls);
	TestFalse(TEXT("losing focus lets the cursor go"), Desktop.bLocked);
	TestEqual(TEXT("without taking it from the other application"), Desktop.Cursor, FIntPoint(900, 900));

	Hold.Begin(Calls, Press);
	TestFalse(TEXT("without focus there is nothing to hold"), Hold.IsHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLookCursorHoldEndsTest,
	"Mattekar.Input.LookCursor.EveryEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLookCursorHoldEndsTest::RunTest(const FString&)
{
	using namespace AcLookCursorHoldTests;
	using Access = FAcBridgeInputTestAccess;
	FHudLayoutTestViewport Fixture;
	APlayerController* Controller = Fixture.World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("the world has a player"), Controller))
	{
		return false;
	}
	ON_SCOPE_EXIT { Controller->Destroy(); };
	const FIntPoint Press(640, 360);

	// Each end gets an input of its own, looking, with the mouse gone 3000 px from the press.
	const auto CheckEnd = [&](const TCHAR* End, bool bFocusKept, TFunctionRef<void(UAcBridgeInput&)> Finish)
	{
		FDesktop Desktop;
		TStrongObjectPtr<UAcBridgeInput> Input(NewObject<UAcBridgeInput>());
		Access::SetBoundPlayerController(*Input, Controller);
		Access::SetInWorld(*Input, true);
		Access::SetLookCursorCalls(*Input, Desktop.MakeCalls());
		Desktop.Cursor = Press;
		Input->SetLookCursorHidden(true);
		Input->HoldLookCursor(FVector2D(Press));
		Access::SetMouseLookActive(*Input, true);
		TestTrue(FString::Printf(TEXT("%s: the look holds the cursor"), End), Desktop.bLocked);
		const FIntPoint Moved(Press.X + 3000, Press.Y);
		Desktop.Cursor = Moved;
		Desktop.bFocused = bFocusKept;
		Finish(*Input);
		TestFalse(FString::Printf(TEXT("%s: the cursor is let go"), End), Desktop.bLocked);
		TestEqual(FString::Printf(TEXT("%s: where the cursor ends"), End), Desktop.Cursor, bFocusKept ? Press : Moved);
	};

	CheckEnd(TEXT("button up"), true, [&](UAcBridgeInput& Input)
	{
		FAcGameInputPreprocessor Preprocessor(&Input);
		Preprocessor.HandleMouseButtonUpEvent(FSlateApplication::Get(), RightButtonAt(Press, false));
	});
	CheckEnd(TEXT("a release heard only by Enhanced Input"), true, [](UAcBridgeInput& Input)
	{
		Access::ReleaseLook(Input);
	});
	CheckEnd(TEXT("Alt+Tab"), false, [](UAcBridgeInput& Input) { Access::SetApplicationActive(Input, false); });
	CheckEnd(TEXT("a text field opening"), true, [](UAcBridgeInput& Input) { Access::SetTextEntryFocused(Input, true); });
	CheckEnd(TEXT("a shell or the free camera taking input"), true, [](UAcBridgeInput& Input)
	{
		Input.SetCinematicInputBlocked(true);
	});
	CheckEnd(TEXT("logout"), true, [](UAcBridgeInput& Input) { Input.Shutdown(); });
	CheckEnd(TEXT("a left drag whose viewport was destroyed"), true, [](UAcBridgeInput& Input)
	{
		Access::SetMouseLookActive(Input, false);
		Access::CancelOrbitWithoutViewport(Input, true);
	});

	// A right press hides and holds before the look starts; a left press refused in between must not end it.
	FDesktop Desktop;
	TStrongObjectPtr<UAcBridgeInput> Input(NewObject<UAcBridgeInput>());
	Access::SetLookCursorCalls(*Input, Desktop.MakeCalls());
	Input->SetLookCursorHidden(true);
	Input->HoldLookCursor(FVector2D(Press));
	Access::CancelOrbitWithoutViewport(*Input, false);
	TestTrue(TEXT("a cancelled left press leaves the right button's hold alone"), Desktop.bLocked);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLookCursorHoldSwitchTest,
	"Mattekar.Input.LookCursor.Switch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLookCursorHoldSwitchTest::RunTest(const FString&)
{
	using namespace AcLookCursorHoldTests;
	IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.LookCursorRestore"));
	if (!TestNotNull(TEXT("the switch exists"), Switch))
	{
		return false;
	}
	const bool bBefore = Switch->GetBool();
	ON_SCOPE_EXIT { Switch->SetWithCurrentPriority(bBefore); };
	FDesktop Desktop;
	TStrongObjectPtr<UAcBridgeInput> Input(NewObject<UAcBridgeInput>());
	FAcBridgeInputTestAccess::SetLookCursorCalls(*Input, Desktop.MakeCalls());

	Switch->SetWithCurrentPriority(false);
	Input->HoldLookCursor(FVector2D::ZeroVector);
	TestFalse(TEXT("off, a look leaves the cursor alone"), Desktop.bLocked);

	Switch->SetWithCurrentPriority(true);
	Input->HoldLookCursor(FVector2D::ZeroVector);
	Desktop.Cursor = FIntPoint(50, 50);
	Switch->SetWithCurrentPriority(false);
	Input->SetLookCursorHidden(false);
	TestFalse(TEXT("switched off mid-look, the look still lets go"), Desktop.bLocked);
	TestEqual(TEXT("and puts the cursor back"), Desktop.Cursor, FIntPoint::ZeroValue);
	return true;
}

#endif
