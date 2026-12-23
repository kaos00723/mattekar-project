#pragma once

#include "AcDomain.h"
#include "Templates/SharedPointer.h"
#include "AcPickDebugDomain.generated.h"

class FSlateWindowElementList;
class SWidget;
class UAcBridgeSubsystem;
class UGameViewportClient;
struct FAcWorldPickReport;
struct FGeometry;

/**
 * The cursor-pick debug display (`ac.PickDebug 1`). Each frame it runs the same pick a click
 * would and shows every object the pick weighed: its pick shapes in the world (mesh triangle
 * hit, per-bone boxes, bounds box), and on a Slate overlay a label per object with the verdict
 * and the numbers behind it, the cursor's near-miss ring, the first opaque surface the ray met,
 * and a panel listing the same with the last click's pick beneath.
 *
 * `ac.PickDebug.Freeze` holds the current pick so the camera can move around it;
 * `ac.PickDebug.Dump [nonce]` logs it as AC_PICK lines. `ac.PickDebug.At` and `ac.PickDebug.Grid`
 * pick at viewport positions without the mouse, whether or not the display is on. While the display is on, every select,
 * use and examine click logs its pick the same way (AC_PICK_CLICK).
 *
 * Registered after UAcCursorDomain, the other per-frame pick consumer; it only reads the mirror.
 */
UCLASS()
class ACBRIDGE_API UAcPickDebugDomain final : public UAcDomain
{
	GENERATED_BODY()

public:
	//~ UAcDomain
	virtual void Initialize(UAcBridgeSubsystem& Owner) override;
	virtual void Deinitialize() override;
	virtual void TickDomain(const FAcFrameContextV2& Ctx, float Dt) override;
	virtual void OnBridgeLost() override;

	/** True while the display is on: the subsystem then reports its click picks here. */
	static bool IsEnabled();
	/** A click's pick, made by the subsystem: logged, and listed until the next one. */
	void NoteCommandPick(const FAcWorldPickReport& Report, const FString& Verbs);
	/** Toggle holding the current pick; returns the new state. */
	bool ToggleFreeze();
	/** Log the current pick (or, with none yet, the last click's) as AC_PICK lines. */
	void Dump(const FString& Nonce) const;
	/** Log what a click at a viewport fraction (0..1 across and down) picks, as AC_PICK lines. */
	void DumpAt(const FVector2D& ViewportFraction, const FString& Nonce) const;
	/** Pick at the centre of every cell of a grid over the viewport; log the map of picks and what a pick costs. */
	void DumpGrid(int32 Columns, int32 Rows, const FString& Nonce) const;
	/** The overlay's paint: labels, cursor ring and panel, projected with this frame's camera. */
	int32 PaintOverlay(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const;

private:
	void DrawWorldShapes(const FAcWorldPickReport& Report) const;
	/** The Slate screen position of a viewport fraction; false with no game viewport. */
	bool FindScreenPosition(const FVector2D& ViewportFraction, FVector2D& OutPosition) const;
	void EnsureOverlay();
	void TeardownOverlay();

	UPROPERTY(Transient)
	TObjectPtr<UAcBridgeSubsystem> Subsystem = nullptr;

	TWeakObjectPtr<UGameViewportClient> OverlayViewport;
	TSharedPtr<SWidget> Overlay;

	TSharedPtr<FAcWorldPickReport> LiveReport;
	TSharedPtr<FAcWorldPickReport> ClickReport;
	FString ClickVerbs;
	double ClickSeconds = 0.0;
	uint32 PlayerObjectId = 0;
	bool bFrozen = false;
};
