#include "AcPreWorldDomain.h"

#include "AcBridgeSubsystem.h"
#include "AcLobbyDomain.h"
#include "AcNativeSessionTypes.h"
#include "AcRetailRosterScreen.h"
#include "AcRetailCreationScreen.h"
#include "AcCharacterPreviewStage.h"
#include "AcTeleportGate.h"
#include "AcUiZBands.h"
#include "AcLegacyViewUtilities.h"
#include "AcSettingsModel.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "MattekarSettingsSubsystem.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"

bool UAcPreWorldDomain::IsRosterViewTogglePress(const FKeyEvent& Event) const
{
	const FName Toggle = AcLegacyViewPrivate::OriginalViewToggleAction;
	const UWorld* World = Subsystem ? Subsystem->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const UMattekarSettingsSubsystem* Settings =
		GameInstance ? GameInstance->GetSubsystem<UMattekarSettingsSubsystem>() : nullptr;
	const UAcSettingsModel* SettingsModel = Settings ? Settings->GetSettingsModel() : nullptr;
	if (!SettingsModel)
	{
		// No settings to read (a test world): the Modern keys.
		return (Event.GetKey() == EKeys::G || Event.GetKey() == EKeys::F7) && !Event.IsAltDown() &&
			!Event.IsControlDown() && !Event.IsShiftDown() && !Event.IsCommandDown();
	}
	// The player's own toggle keys, as in the world (#5940). On retail's screens F7 also works when the player
	// bound no key, as Original View's in-world fallback does, so the way back is never lost.
	const FAcInputBindingSet& Bindings = SettingsModel->GetCommittedBindings();
	if (Bindings.MatchesKeyboardPress(Toggle, Event.GetKey(), Event.GetModifierKeys()))
	{
		return true;
	}
	return (RetailRosterScreen || RetailCreationScreen) && !Bindings.HasKeyboardBinding(Toggle) &&
		Event.GetKey() == EKeys::F7 && !Event.IsAltDown() && !Event.IsControlDown() && !Event.IsShiftDown() &&
		!Event.IsCommandDown();
}

bool UAcPreWorldDomain::HandleNativeRosterViewKey(const FKeyEvent& Event)
{
	if (!IsRosterViewTogglePress(Event) || !Lobby || !Model || !Model->IsValid() || Model->IsStale() ||
		(Model->GetMode() != EAcPreWorldPresentationMode::CharacterList &&
		 Model->GetMode() != EAcPreWorldPresentationMode::Creating))
	{
		return false;
	}
	const FAcNativeSessionUpdate* Update = Lobby->GetNativeUpdate();
	const UAcTeleportGate* Portal = Subsystem ? Subsystem->GetDomain<UAcTeleportGate>() : nullptr;
	if (!Update || Update->Phase != EAcNativeSessionPhase::CharacterList ||
		(Portal && Portal->IsPreWorldPresentationPending()))
	{
		return false;
	}
	if (Event.IsRepeat())
	{
		return true;
	}
	if (RetailRosterScreen || RetailCreationScreen)
	{
		bPreferRetailRoster = false;
		TeardownRetailRosterScreen();
		EnsureScreen();
		RestoreScreenFocusAfterModal();
	}
	else
	{
		bPreferRetailRoster = Model->GetMode() == EAcPreWorldPresentationMode::Creating
			? EnsureRetailCreationScreen() : EnsureRetailRosterScreen();
	}
	return true;
}

bool UAcPreWorldDomain::EnsureRetailRosterScreen()
{
	if (RetailRosterScreen)
	{
		return true;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	UAcRetailRosterScreen* Candidate = CreateWidget<UAcRetailRosterScreen>(World, UAcRetailRosterScreen::StaticClass());
	const FAcNativeSessionUpdate* Update = Lobby->GetNativeUpdate();
	if (!Candidate || !Update || !Candidate->Prepare(*this, Update->WorldName))
	{
		return false;
	}
	Candidate->AddToViewport(AcUiZBands::PreWorld);
	if (!Candidate->IsInViewport())
	{
		return false;
	}
	TeardownRetailRosterScreen();
	RetailRosterScreen = Candidate;
	TeardownScreen();
	CoveredWorldRendering.SetViewport(World->GetGameViewport());
	RetailRosterScreen->SetKeyboardFocus();
	return true;
}

void UAcPreWorldDomain::TeardownRetailRosterScreen()
{
	if (RetailCreationScreen)
	{
		RetailCreationScreen->RemoveFromParent();
		RetailCreationScreen = nullptr;
		CoveredWorldRendering.SetViewport(nullptr);
	}
	if (RetailRosterScreen)
	{
		RetailRosterScreen->RemoveFromParent();
		RetailRosterScreen = nullptr;
		CoveredWorldRendering.SetViewport(nullptr);
	}
}

bool UAcPreWorldDomain::EnsureRetailCreationScreen()
{
	if (RetailCreationScreen) { return true; }
	UWorld* World = GetWorld();
	if (!World || !NativeCreation) { return false; }
	UAcRetailCreationScreen* Candidate = CreateWidget<UAcRetailCreationScreen>(World, UAcRetailCreationScreen::StaticClass());
	if (!Candidate || !Candidate->Prepare(*this)) { return false; }
	Candidate->AddToViewport(AcUiZBands::PreWorld);
	if (!Candidate->IsInViewport()) { return false; }
	TeardownRetailRosterScreen();
	RetailCreationScreen = Candidate;
	RetailCreationScreen->SetPreviewFigure(PreviewStage ? PreviewStage->GetFigureMaterial() : nullptr);
	TeardownScreen();
	CoveredWorldRendering.SetViewport(World->GetGameViewport());
	RetailCreationScreen->SetKeyboardFocus();
	return true;
}
