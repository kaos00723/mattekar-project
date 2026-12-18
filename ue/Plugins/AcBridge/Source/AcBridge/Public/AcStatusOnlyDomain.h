#pragma once

#include "AcDomain.h"
#include "Containers/Set.h"
#include "MattekarPlayerSettings.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "AcStatusOnlyDomain.generated.h"

class SAcStatusOnlyPanel;
class UAcBridgeSubsystem;
class UAcCharacterDomain;
class UAcChatDomain;
class UAcLegacyViewDomain;
class UAcLinkStatusDomain;
class UAcLobbyDomain;
class UAcTeleportGate;
class UAcUiModel;
class UGameViewportClient;
struct FAcStatusOnlyPanelSnapshot;
class FAcStatusOnlyWindow;

/** Focus/hibernation state tracked by UAcStatusOnlyDomain (#8437). */
enum class EAcStatusOnlyState : uint8
{
	Active,
	Debouncing,
	Hibernated,
};

/** Manual override layered over focus-driven Status-only hibernation. */
enum class EAcStatusOnlyManualOverride : uint8
{
	None,
	ForceHibernate,
	ForceResume,
};

/** Pure inputs for one tick of FAcStatusOnlyStateMachine. */
struct ACBRIDGE_API FAcStatusOnlyInput
{
	bool bInWorld = false;
	bool bNativeBackend = false;
	bool bRemasteredView = true;
	bool bWorldExitVisual = false;
	bool bHasFocus = true;
	EAcUnfocusedMode UnfocusedMode = EAcUnfocusedMode::Full;
	EAcStatusOnlyManualOverride ManualOverride = EAcStatusOnlyManualOverride::None;
	float DebounceSeconds = 4.0f;
	float DeltaSeconds = 0.0f;
};

/**
 * Pure focus/debounce/eligibility state machine for Status-only world hibernation (#8437).
 * Kept free of engine globals so automation tests can exercise every transition deterministically.
 */
class ACBRIDGE_API FAcStatusOnlyStateMachine final
{
public:
	static constexpr float MaxStepDeltaSeconds = 0.5f;

	/** True when the session is eligible for Status-only hibernation (Native, in-world, Remastered, not logging out). */
	static bool CanHibernate(const FAcStatusOnlyInput& Input);

	/** Advance one frame; returns true while world presentation should be hibernated. */
	bool Step(const FAcStatusOnlyInput& Input);

	void Reset();

	EAcStatusOnlyState GetState() const { return State; }
	float GetUnfocusedElapsedSeconds() const { return UnfocusedElapsedSeconds; }

private:
	EAcStatusOnlyState State = EAcStatusOnlyState::Active;
	float UnfocusedElapsedSeconds = 0.0f;
};

/**
 * Drives automatic Status-only world hibernation when an opt-in Native client loses focus (#8437).
 *
 * Registered last in UAcBridgeSubsystem::Domains (ADR 0010) so every domain its status presentation
 * reads (character, vitals, target, radar/position, link status, chat, lobby, legacy view, teleport gate)
 * has already ticked this frame. Focus loss can start hibernation. Restore or the bound action
 * ends it, without needing the world presentation domains to run while parked.
 */
UCLASS()
class ACBRIDGE_API UAcStatusOnlyDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void Deinitialize() override;
	void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	void OnBridgeLost() override;

	/** Manually park or unpark Status-only mode. */
	void ToggleManualHibernate();
	bool IsManualHibernateActive() const { return ManualOverride == EAcStatusOnlyManualOverride::ForceHibernate; }
	EAcStatusOnlyManualOverride GetManualOverride() const { return ManualOverride; }

	EAcStatusOnlyState GetState() const { return StateMachine.GetState(); }
	float GetUnfocusedElapsedSeconds() const { return StateMachine.GetUnfocusedElapsedSeconds(); }
	bool IsStatusPanelMounted() const { return StatusPanel.IsValid(); }
	bool IsStatusWindowActive() const { return StatusWindow.IsValid(); }

	static float GetDebounceSeconds();
	static float GetMaxFps();

private:
	friend class FAcStatusOnlyDirectHibernateResumeTest;

	void RestorePresentation();
	void RestoreStatusWindow();
	void EnsureStatusPanel(UGameViewportClient& Viewport);
	void RemoveStatusPanel();
	FAcStatusOnlyPanelSnapshot BuildPanelSnapshot(const FAcFrameContextV2& Ctx);

	UPROPERTY(Transient)
	TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcLobbyDomain> Lobby = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcLegacyViewDomain> LegacyView = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcTeleportGate> TeleportGate = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcCharacterDomain> CharacterDomain = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcLinkStatusDomain> LinkStatusDomain = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcChatDomain> ChatDomain = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAcUiModel> UiModel = nullptr;

	TSharedPtr<SAcStatusOnlyPanel> StatusPanel;
	TSharedPtr<FAcStatusOnlyWindow> StatusWindow;
	TWeakObjectPtr<UGameViewportClient> PanelViewport;

	FAcStatusOnlyStateMachine StateMachine;
	EAcStatusOnlyManualOverride ManualOverride = EAcStatusOnlyManualOverride::None;
	bool bOwnedHibernation = false;
	bool bCompactPanel = false;

	/** #8700: the component groups this character has carried this session, kept at 0 once gone. */
	TSet<int64> SeenComponentGroups;
	uint32 SeenComponentsPlayerIid = 0;
};
