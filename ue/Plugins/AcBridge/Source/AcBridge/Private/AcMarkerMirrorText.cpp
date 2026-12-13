// #7898: Decal's world text paints in Slate after the temporal upscaler. As scene text it was thin,
// masked glyphs that FSR and XeSS accumulate into history and smear into an unreadable smudge (TSR
// kept it). The marker actors stay, posed as before, for Original View, which draws their text itself.

#include "AcMarkerMirror.h"

#include "AcBridgeSubsystem.h"
#include "AcMarkerText.h"
#include "AcObjectMirror.h"
#include "AcUiZBands.h"
#include "ac_decal_markers.h"

#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/TextRenderComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

static TAutoConsoleVariable<int32> CVarDecalTextOverlay(
	TEXT("ac.DecalTextOverlay"), 1,
	TEXT("#7898: 1 (the default) paints Decal plugins' world text in a Slate overlay after the upscaler; ")
	TEXT("0 draws it as scene text, as before, for a before/after comparison."),
	ECVF_Default);

/** Sight traces a tick, round robin over the labels (UtilityBelt can tag every NPC and portal in a town). */
static constexpr int32 GTextSightBudget = 16;
/** The labels' black outline, which keeps a light name readable over sky or snow. */
static constexpr int32 GTextOutlineSize = 1;
static constexpr float GTextOutlineAlpha = 0.85f;

class SAcMarkerText final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAcMarkerText) {}
		SLATE_ARGUMENT(TWeakObjectPtr<const UAcMarkerMirror>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Owner = Args._Owner;
		SetVisibility(EVisibility::HitTestInvisible);
		ForceVolatile(true); // the labels and the camera move every frame
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D::ZeroVector;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
	{
		const UAcMarkerMirror* Markers = Owner.Get();
		if (!Markers || !FSlateApplication::IsInitialized())
		{
			return LayerId;
		}
		return Markers->PaintWorldText(AllottedGeometry, OutDrawElements, LayerId);
	}

private:
	TWeakObjectPtr<const UAcMarkerMirror> Owner;
};

void UAcMarkerMirror::UpdateTextLabels(uint32 PlayerGuid)
{
	const bool bOverlay = CVarDecalTextOverlay.GetValueOnGameThread() != 0;
	TArray<FAcMarkerLabel> Labels;
	TArray<uint32> Anchors;
	TArray<bool> Untraced;
	for (const TPair<uint32, FAcMarkerSpec>& Entry : MarkerSpecs)
	{
		const FAcMarkerSpec& Spec = Entry.Value;
		if (Spec.VisualKind != AC_MK_VIS_TEXT)
		{
			continue;
		}
		const TWeakObjectPtr<AActor>* Marker = MarkerActors.Find(Entry.Key);
		AActor* Actor = Marker ? Marker->Get() : nullptr;
		UTextRenderComponent* Text = Actor ? Actor->FindComponentByClass<UTextRenderComponent>() : nullptr;
		if (!Text)
		{
			continue;
		}
		// The scene text draws only when the overlay is switched off; posing and Original View are unchanged.
		Text->SetHiddenInGame(bOverlay);
		if (!bOverlay || Actor->IsHidden())
		{
			continue;
		}
		FAcMarkerLabel& Label = Labels.AddDefaulted_GetRef();
		Label.Id = Entry.Key;
		Label.Location = Text->GetComponentLocation();
		Label.WorldSize = Text->WorldSize;
		Label.Lines = AcMarkerText::SplitLines(Text->Text.ToString());
		Label.Color = FLinearColor(FColor(Text->TextRenderColor.R, Text->TextRenderColor.G, Text->TextRenderColor.B));
		// A label not yet traced stays hidden until its first trace, this tick (below), so it never
		// flashes through a wall.
		const bool* Sight = TextSight.Find(Entry.Key);
		Label.bInSight = Sight && *Sight;
		Anchors.Add(Spec.AnchorKind == AC_MK_ANCHOR_OBJECT ? Spec.AnchorGuid : 0);
		Untraced.Add(Sight == nullptr);
	}

	// Sight: a label behind a wall hides, as the depth-tested scene text did. The pick occlusion's
	// semantics (ECC_Camera, complex), ignoring the player and the object the label is anchored to.
	UWorld* World = GetWorld();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const bool bCanTrace = !Labels.IsEmpty() && Controller && Controller->PlayerCameraManager && Mirror;
	if (bCanTrace)
	{
		const FVector Eye = Controller->PlayerCameraManager->GetCameraCacheView().Location;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AcDecalTextSight), /*bTraceComplex*/ true);
		if (AActor* Player = Mirror->FindMirroredActor(PlayerGuid))
		{
			Params.AddIgnoredActor(Player);
		}
		const auto TraceSight = [&](int32 Index)
		{
			FAcMarkerLabel& Label = Labels[Index];
			FCollisionQueryParams LabelParams = Params;
			if (AActor* Anchor = Anchors[Index] != 0 ? Mirror->FindMirroredActor(Anchors[Index]) : nullptr)
			{
				LabelParams.AddIgnoredActor(Anchor);
			}
			FHitResult Hit;
			Label.bInSight = !World->LineTraceSingleByChannel(Hit, Eye, Label.Location, ECC_Camera, LabelParams);
		};
		// One budget a tick: new labels first (each stays hidden until traced), then the rest round robin.
		int32 Budget = GTextSightBudget;
		for (int32 Index = 0; Index < Labels.Num() && Budget > 0; ++Index)
		{
			if (Untraced[Index])
			{
				TraceSight(Index);
				Untraced[Index] = false;
				--Budget;
			}
		}
		const int32 Count = FMath::Min(Budget, Labels.Num());
		TextSightCursor = TextSightCursor % Labels.Num();
		for (int32 Step = 0; Step < Count; ++Step)
		{
			const int32 Index = (TextSightCursor + Step) % Labels.Num();
			if (!Untraced[Index])
			{
				TraceSight(Index);
			}
		}
		TextSightCursor = (TextSightCursor + Count) % Labels.Num();
	}
	TextSight.Reset();
	for (int32 Index = 0; Index < Labels.Num(); ++Index)
	{
		if (!Untraced[Index])
		{
			TextSight.Add(Labels[Index].Id, Labels[Index].bInSight); // still untraced: first in a later tick
		}
	}
	TextLabels = MoveTemp(Labels);
	if (TextLabels.IsEmpty())
	{
		TeardownTextOverlay();
	}
	else
	{
		EnsureTextOverlay();
	}
}

int32 UAcMarkerMirror::PaintWorldText(const FGeometry& Geometry, FSlateWindowElementList& OutDrawElements,
	int32 LayerId) const
{
	const UWorld* World = GetWorld();
	APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	const FVector2f LocalSize = UE::Slate::CastToVector2f(Geometry.GetLocalSize());
	if (TextLabels.IsEmpty() || !Controller || !Controller->PlayerCameraManager || !Viewport ||
		LocalSize.X <= 0.0f || LocalSize.Y <= 0.0f)
	{
		return LayerId;
	}
	FVector2D PixelSize = FVector2D::ZeroVector;
	Viewport->GetViewportSize(PixelSize);
	if (PixelSize.X <= 0.0)
	{
		return LayerId;
	}
	const float PixelToLocal = LocalSize.X / static_cast<float>(PixelSize.X);
	const FMinimalViewInfo& View = Controller->PlayerCameraManager->GetCameraCacheView();
	const FVector Forward = View.Rotation.Vector();
	const FVector Up = FRotationMatrix(View.Rotation).GetUnitAxis(EAxis::Z);
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();

	for (const FAcMarkerLabel& Label : TextLabels)
	{
		if (!Label.bInSight || Label.Lines.IsEmpty() ||
			FVector::DotProduct(Label.Location - View.Location, Forward) <= 1.0)
		{
			continue; // hidden by the world, or behind the camera
		}
		FVector2D AnchorPixels = FVector2D::ZeroVector;
		FVector2D TopPixels = FVector2D::ZeroVector;
		if (!Controller->ProjectWorldLocationToScreen(Label.Location, AnchorPixels) ||
			!Controller->ProjectWorldLocationToScreen(Label.Location + Up * Label.WorldSize, TopPixels))
		{
			continue;
		}
		FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 10);
		Font.Size = AcMarkerText::FontSizeForLineHeight(
			AcMarkerText::ProjectedLineHeight(AnchorPixels, TopPixels, PixelToLocal));
		Font.OutlineSettings.OutlineSize = GTextOutlineSize;
		Font.OutlineSettings.OutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, GTextOutlineAlpha);

		// Centred on the anchor both ways, as the TextRender was (EHTA_Center, EVRTA_TextCenter).
		TArray<FVector2f, TInlineAllocator<4>> Sizes;
		float BlockHeight = 0.0f;
		for (const FString& Line : Label.Lines)
		{
			const FVector2f Size = UE::Slate::CastToVector2f(Measure->Measure(Line, Font));
			Sizes.Add(Size);
			BlockHeight += Size.Y;
		}
		const FVector2f Anchor = UE::Slate::CastToVector2f(AnchorPixels) * PixelToLocal;
		float Top = Anchor.Y - BlockHeight * 0.5f;
		for (int32 Index = 0; Index < Label.Lines.Num(); ++Index)
		{
			const FVector2f TopLeft(FMath::RoundToFloat(Anchor.X - Sizes[Index].X * 0.5f), FMath::RoundToFloat(Top));
			Top += Sizes[Index].Y;
			if (TopLeft.X > LocalSize.X || TopLeft.Y > LocalSize.Y || TopLeft.X + Sizes[Index].X < 0.0f ||
				TopLeft.Y + Sizes[Index].Y < 0.0f)
			{
				continue; // off screen
			}
			FSlateDrawElement::MakeText(OutDrawElements, LayerId,
				Geometry.ToPaintGeometry(Sizes[Index], FSlateLayoutTransform(TopLeft)), Label.Lines[Index], Font,
				ESlateDrawEffect::None, Label.Color);
		}
	}
	return LayerId + 1;
}

void UAcMarkerMirror::EnsureTextOverlay()
{
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (TextOverlay.IsValid() && TextOverlayViewport.Get() == Viewport)
	{
		return;
	}
	TeardownTextOverlay();
	if (!Viewport)
	{
		return; // no viewport yet: try again next tick
	}
	TextOverlay = SNew(SAcMarkerText).Owner(this);
	Viewport->AddViewportWidgetContent(TextOverlay.ToSharedRef(), AcUiZBands::DecalWorldText);
	TextOverlayViewport = Viewport;
}

void UAcMarkerMirror::TeardownTextOverlay()
{
	if (TextOverlay.IsValid())
	{
		if (UGameViewportClient* Viewport = TextOverlayViewport.Get())
		{
			Viewport->RemoveViewportWidgetContent(TextOverlay.ToSharedRef());
		}
	}
	TextOverlay.Reset();
	TextOverlayViewport.Reset();
}
