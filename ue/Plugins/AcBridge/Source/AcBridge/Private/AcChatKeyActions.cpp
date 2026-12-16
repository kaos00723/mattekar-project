#include "AcChatDomain.h"

#include "AcBridgeInput.h"
#include "AcBridgeSubsystem.h"
#include "AcChat.h"
#include "AcEditHudDomain.h"
#include "AcLayoutProfileStore.h"
#include "AcUiWindowManager.h"
#include "Components/EditableTextBox.h"
#include "Engine/Console.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"

/** #8565: shows or hides the Chat window as Edit HUD's "Show on the HUD" does. Unbound by default. */
static const FName GAcChatWindowToggleAction(TEXT("ui.chat_window_toggle"));
/** #8565: how long a reveal waits for the entry to take the keyboard before it gives up and hides again. */
static constexpr double GAcComposeRevealGraceSeconds = 0.5;

bool UAcChatDomain::ToggleChatWindowShown()
{
	UAcUiWindowManager* WindowManager = GetWindowManager();
	if (!MainChatWidget || !WindowManager || UAcEditHudDomain::IsEditingIn(GetWidgetWorld()) ||
		!MainChatWidget->CanHideElement())
	{
		// Edit HUD holds its own change to Chat until Done; outside a HUD element (the retail-hosted window) nothing hides.
		return false;
	}
	const FName Id(AcLayoutProfileFormat::ChatPanelKey);
	const bool bShow = MainChatWidget->IsElementHidden();
	FAcLayoutProfileStore& Store = WindowManager->GetLayoutProfiles();
	if (!Store.SetPanelVisible(Id, bShow, FPlatformTime::Seconds()))
	{
		return false;
	}
	MainChatWidget->ApplyElementLook(Store.Find(Id));
	return true;
}

void UAcChatWidget::RevealForCompose()
{
	if (Role != EAcChatWindowRole::Primary || !IsElementHidden())
	{
		return;
	}
	ComposeRevealSeconds = FPlatformTime::Seconds();
	bComposeRevealHeldKeyboard = false;
	SetElementRevealed(true);
}

void UAcChatWidget::NoteComposeFocus()
{
	// The entry took the keyboard: from now on, its losing it ends the reveal, even before the next tick.
	if (IsElementRevealed() && ChatEntry && ChatEntry->HasKeyboardFocus())
	{
		bComposeRevealHeldKeyboard = true;
	}
}

void UAcChatWidget::TickComposeReveal()
{
	if (!IsElementRevealed())
	{
		return;
	}
	if (!IsElementHidden())
	{
		// Shown again (Edit HUD, Reset, the toggle key): nothing to put back.
		SetElementRevealed(false);
		return;
	}
	if (ChatEntry && ChatEntry->HasKeyboardFocus())
	{
		bComposeRevealHeldKeyboard = true;
		return;
	}
	// Sent, Escaped or clicked away: hidden again. A reveal whose entry never took the keyboard gives up after a moment.
	if (bComposeRevealHeldKeyboard || FPlatformTime::Seconds() - ComposeRevealSeconds > GAcComposeRevealGraceSeconds)
	{
		bComposeRevealHeldKeyboard = false;
		SetElementRevealed(false);
	}
}

bool UAcChatWidget::ToggleEntryForKey()
{
	if (Role != EAcChatWindowRole::Primary || !ChatEntry || !ChatEntry->IsVisible() ||
		!(IsEffectivelyShown() || IsRetailWindowHosted()))
	{
		return false;
	}
	if (ChatEntry->HasKeyboardFocus())
	{
		return DismissForEscape();
	}
	if (IsOtherTextEntryFocused())
	{
		return false;
	}
	FocusEntryUnchecked();
	return true;
}

bool UAcChatDomain::HandleChatActionKeyDown(const FKeyEvent& Event)
{
	const FName Key = Event.GetKey().GetFName();
	if (Event.IsRepeat())
	{
		return ClaimedChatActionKeys.Contains(Key);
	}
	ClaimedChatActionKeys.Remove(Key);
	const UAcBridgeInput* Input = Subsystem ? Subsystem->GetInputSource() : nullptr;
	const UWorld* World = GetWidgetWorld();
	const UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!MainChatWidget || !Input || Input->IsKeyboardOwnedElsewhere() || !Viewport ||
		(Viewport->ViewportConsole && Viewport->ViewportConsole->ConsoleActive()))
	{
		return false;
	}
	if (Input->MatchesCommittedAction(GAcChatWindowToggleAction, Event))
	{
		if (ToggleChatWindowShown())
		{
			ClaimedChatActionKeys.Add(Key);
			return true;
		}
		return false;
	}
	if (Input->MatchesCommittedAction(TEXT("ui.chat_entry_toggle"), Event))
	{
		if (MainChatWidget->ToggleEntryForKey())
		{
			ClaimedChatActionKeys.Add(Key);
			return true;
		}
		return false;
	}
	if (MainChatWidget->IsRetailWindowHosted())
	{
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FName Action(*FString::Printf(TEXT("ui.floating_chat.%d"), Index + 1));
			if (Input->MatchesCommittedAction(Action, Event))
			{
				MainChatWidget->ToggleRetailFloatingWindow(Index);
				ClaimedChatActionKeys.Add(Key);
				return true;
			}
		}
	}
	return false;
}

void UAcChatDomain::HandleChatActionKeyUp(const FKeyEvent& Event)
{
	ClaimedChatActionKeys.Remove(Event.GetKey().GetFName());
}

void UAcChatWidget::TickChatKeyActions()
{
	if (Role != EAcChatWindowRole::Primary || !OwnerDomain)
	{
		return;
	}
	// Controller and gamepad submissions use the same press buffer as the other UI actions.
	// A key handled by the Slate preprocessor never reaches that buffer.
	if (OwnerDomain->ConsumeInputAction(TEXT("ui.chat_entry_toggle")))
	{
		ToggleEntryForKey();
	}
	if (OwnerDomain->ConsumeInputAction(GAcChatWindowToggleAction))
	{
		OwnerDomain->ToggleChatWindowShown();
	}
	if (IsRetailWindowHosted())
	{
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FName Action(*FString::Printf(TEXT("ui.floating_chat.%d"), Index + 1));
			if (OwnerDomain->ConsumeInputAction(Action))
			{
				ToggleRetailFloatingWindow(Index);
			}
		}
	}
}
