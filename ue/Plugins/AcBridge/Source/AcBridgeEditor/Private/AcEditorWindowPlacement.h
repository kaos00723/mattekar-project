#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Ticker.h"
#include "Delegates/Delegate.h"
#include "Math/IntPoint.h"
#include "Math/IntRect.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"

/** Where the editor's main window stands, as this checkout saves it. */
struct FAcEditorWindowState
{
	/** Top-left corner in desktop pixels. For a maximized window, of the rectangle it restores to. */
	FIntPoint Position{FIntPoint::ZeroValue};
	/** Size without the monitor's DPI scale. */
	FVector2D Size{FVector2D::ZeroVector};
	bool bMaximized = false;

	bool operator==(const FAcEditorWindowState& Other) const
	{
		return Position == Other.Position && bMaximized == Other.bMaximized && Size.Equals(Other.Size, 0.5);
	}
};

namespace AcEditorWindowPlacement
{
	/** Rect, unchanged while its title bar can be reached and most of it shows; else moved, and shrunk if it must be, into
	 *  the nearest work area. WorkAreas must not be empty. */
	FIntRect KeepVisible(const FIntRect& Rect, TConstArrayView<FIntRect> WorkAreas);

	/** Rect, stepped down and right until its corner stands clear of every other window's corner, inside its work area. */
	FIntRect StepClear(const FIntRect& Rect, TConstArrayView<FIntRect> Others, TConstArrayView<FIntRect> WorkAreas, int32 Step);

	/** The name that tells this checkout apart: the folder that holds the project folder. */
	FString CheckoutName(const FString& ProjectDir);
}

/**
 * Keeps each checkout's editor window where the user put it (#9310).
 *
 * The engine keeps the main window's place twice: per checkout in [RootWindow], and in the panel layout, which every editor
 * of the Windows user shares and which wins. So an editor opened where the last one closed had stood. Both are written at
 * exit, so a forced end lost a move too. This saves the place shortly after a move or resize, in [Mattekar.EditorWindow] of
 * the checkout's EditorPerProjectUserSettings.ini, and applies it over both while the main window is still hidden. A
 * checkout with nothing saved here opens clear of the other running editors. It also names the checkout in the title.
 */
class FAcEditorWindowPlacement final
{
public:
	FAcEditorWindowPlacement();
	~FAcEditorWindowPlacement();

	FAcEditorWindowPlacement(const FAcEditorWindowPlacement&) = delete;
	FAcEditorWindowPlacement& operator=(const FAcEditorWindowPlacement&) = delete;

private:
	void PlaceMainWindow();
	bool Tick(float DeltaTime);
	void SaveNow();
	void Save(const FAcEditorWindowState& State);

	FTSTicker::FDelegateHandle TickerHandle;
	FDelegateHandle LevelEditorCreatedHandle;
	FDelegateHandle ShutdownHandle;
	bool bPlaced = false;
	/** What a window placed maximized restores to, until it is shown and can be told. */
	TOptional<FIntRect> PendingRestoreRect;
	TOptional<FAcEditorWindowState> LastSeen;
	TOptional<FAcEditorWindowState> LastSaved;
};
