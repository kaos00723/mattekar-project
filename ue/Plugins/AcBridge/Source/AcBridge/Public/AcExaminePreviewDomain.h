#pragma once

#include "AcDomain.h"
#include "AcNativeObjectAppearance.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Engine/EngineTypes.h"
#include "AcExaminePreviewDomain.generated.h"

class APointLight;
class ASceneCapture2D;
class UAcBridgeSubsystem;
class AActor;
class UAcTargetHudWidget;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UPrimitiveComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UWorld;
struct FAcObjectShotSubject;

/** #8701: what the examine preview shows for the object the target frame shows. */
enum class EAcExaminePreviewSource : uint8
{
	/** Nothing: the option is off, the Details are folded, or nothing is known to show. */
	None,
	/** The object's live mirrored actor as the player sees it (Remastered or Classic), captured alone: a creature, a
	 *  player, an item on the ground or wielded. */
	Live,
	/** A stand-in of the object from the native session's model and dress (an item in a pack), drawn only for the
	 *  preview's capture beside the player, lit as a live object is. */
	StandIn,
	/** Its icon, when no model can be shown (a creature out of range, a pack item on the retail backend). */
	Icon,
};

/** #8701: the preview's decisions, pure so they are tested without a world (Mattekar.UI.ExaminePreview.*). */
namespace AcExaminePreview
{
	struct FInputs
	{
		bool bOptionOn = false;
		bool bDetailsShown = false;
		int64 Iid = 0;
		bool bLiveActor = false;
		bool bStandIn = false;
		bool bIconKnown = false;
	};
	/** The live actor (what the player sees), else a stand-in from the native model, else the icon. */
	EAcExaminePreviewSource Choose(const FInputs& Inputs);

	/** One slow turn takes this long, as retail's examine view turns. */
	inline constexpr float TurnSeconds = 12.0f;
	/** The turn is captured at most this often: a full scene capture every frame buys nothing at this speed. */
	inline constexpr float CaptureSeconds = 1.0f / 20.0f;
	/**
	 * How many whole capture steps of CaptureSeconds InOutCarry plus Dt holds; the remainder stays in InOutCarry. The turn
	 * moves only by these steps, so the preview is captured at most at that rate.
	 */
	int32 TakeCaptureSteps(float Dt, float& InOutCarry);

	/** #8728: the view-lighting channel mask shared by the examine capture and its studio lights alone (view channel 1).
	 *  World lights and the player's view stay on default view channel 0, so neither lights the other. */
	FViewLightingChannels StudioViewLightingChannels();
	/** Configures an examine preview scene capture (show flags, no Lumen, isolated view-lighting channel). */
	void ConfigureCapture(USceneCaptureComponent2D& Capture);
	/** Configures one examine preview studio point light (isolated view-lighting channel, all primitive channels, no GI). */
	void ConfigureStudioLight(UPointLightComponent& Light);

	/** #8728: temporarily zeros the world's exposure-scaled per-primitive ambient glow (CPD slot 1:
	 *  ac.NightCharacterAmbient outdoors at night and ac.InteriorObjectAmbient in building interiors) on Components
	 *  for the preview capture alone, restoring their values on destruction. Skips AcOwnPrimitiveData-owned meshes. */
	class FScopedAmbientGlowSuppression final
	{
	public:
		explicit FScopedAmbientGlowSuppression(TConstArrayView<UPrimitiveComponent*> Components);
		~FScopedAmbientGlowSuppression();
		FScopedAmbientGlowSuppression(const FScopedAmbientGlowSuppression&) = delete;
		FScopedAmbientGlowSuppression& operator=(const FScopedAmbientGlowSuppression&) = delete;

	private:
		struct FEntry
		{
			UPrimitiveComponent* Component = nullptr;
			float Value = 0.0f;
		};
		TArray<FEntry, TInlineAllocator<16>> Saved;
	};
}

/**
 * #8701 (a player's request): retail's examine panel shows the object turning in 3D, and so does the target frame's
 * Details (UAcTargetHudWidget's examine preview). While the Details show with Interface's Examine Preview on, this
 * domain captures the object the frame shows:
 * - a shown mirrored actor (a creature, a player, a ground or wielded item) alone, as AcObjectShot frames it, from a
 *   camera circling it slowly under a studio light of its own at a fixed exposure, isolated from world lights via
 *   view-lighting channels (#8728);
 * - else, on the native backend, a stand-in of the object's model and dress from its CreateObject (UAcLobbyDomain::
 *   CopyNativeObjectAppearance; an item in a pack), with its Remastered model, drawn for the capture alone and
 *   captured under the same isolated studio light, so an item looks as it does on the ground or in hand;
 * - else its icon on the kit item slot.
 * Nothing shows until the model is drawn (the room is held meanwhile). It captures only while the Details show and at
 * CaptureSeconds at most; folded, the preview parks: the capture stays for the next showing, rendering nothing, and
 * the stand-in is destroyed (its effects would simulate unseen). Status Only's hibernation tears it down
 * (IsWorldPresentationDomain). Registered after the target HUD domain, whose widget it draws into.
 */
UCLASS()
class ACBRIDGE_API UAcExaminePreviewDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	void Initialize(UAcBridgeSubsystem& Owner) override;
	void Deinitialize() override;
	void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	void OnBridgeLost() override;
	bool IsWorldPresentationDomain() const override { return true; }

	/** Tooling and tests: what the preview shows now. */
	EAcExaminePreviewSource GetSource() const { return Source; }

private:
	void Teardown();
	/** Stops rendering and takes the preview off the widget, keeping the capture for the next showing; destroys the
	 *  stand-in. */
	void Park();
	/** Points the live capture at Subject from the current turn and captures; false when it can't stand. */
	bool UpdateLive(UWorld& World, const FAcObjectShotSubject& Subject, int32 Steps);
	/** Lets go of the live capture's components. */
	void ParkLive();
	/** The stand-in for StandInAppearance above the player, dressed; null while it can't stand or still dresses. */
	AActor* UpdateStandIn(UWorld& World, uint32 PlayerId);
	void DestroyStandIn();
	bool ShowIcon(UAcTargetHudWidget& Widget, int64 Iid) const;

	UPROPERTY(Transient) TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;
	UPROPERTY(Transient) TObjectPtr<AActor> StandIn = nullptr;
	/** The object's scene colour and coverage under the studio light, and the character preview's figure material that
	 *  exposes, tone-maps and sets it onto the plate. */
	UPROPERTY(Transient) TObjectPtr<ASceneCapture2D> LiveCapture = nullptr;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> LiveTarget = nullptr;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LiveFigure = nullptr;
	/** The preview's studio light (the character preview stage's key, fill and rim), shown only for the capture: hidden
	 *  again before the player's view draws, so it never lights the world. */
	UPROPERTY(Transient) TObjectPtr<APointLight> KeyLight = nullptr;
	UPROPERTY(Transient) TObjectPtr<APointLight> FillLight = nullptr;
	UPROPERTY(Transient) TObjectPtr<APointLight> RimLight = nullptr;
	TWeakObjectPtr<UAcTargetHudWidget> ShownOn;
	EAcExaminePreviewSource Source = EAcExaminePreviewSource::None;
	int64 ShownIid = 0;
	/** The live turn (degrees from the object's front), the framing radius it keeps (only grows, per object). */
	float LiveYawDegrees = 0.0f;
	double LiveRadius = 0.0;
	/** Time toward the next capture step. */
	float CaptureCarry = 0.0f;
	bool bFirstCapture = true;
	/** The object the live target last captured: it shows from the frame after, never a frame of the one before. */
	uint32 LiveCapturedId = 0;
	/** The setup the stand-in was spawned for, and the dress (appearance signature) applied to it. */
	uint32 StandInSetupId = 0;
	uint32 StandInSignature = 0;
	bool bStandInDressed = false;
	/** How long this object has been shown: its icon waits a moment, so a model coming a frame later wins without a swap. */
	float ShownSeconds = 0.0f;
	/** The native model and dress the stand-in wears (Source StandIn). */
	FAcNativeObjectAppearance StandInAppearance;
};
