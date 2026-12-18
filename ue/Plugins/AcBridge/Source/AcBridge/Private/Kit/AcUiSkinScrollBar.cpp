#include "Kit/AcUiSkinScrollBar.h"

#include "AcUiSkin.h"
#include "Components/ScrollBox.h"
#include "Containers/Ticker.h"
#include "Kit/AcUiKitSkin.h"
#include "Kit/SAcUiSkinPaint.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/Children.h"
#include "Layout/Geometry.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SPanel.h"

namespace AcUiSkinScrollBar
{
	/** One bar's look and the Slate parts it paints over, which the painter reads each frame. */
	struct FBarState
	{
		EAcUiScrollLook Look = EAcUiScrollLook::Standard;
		EOrientation Orientation = Orient_Vertical;
		bool bActive = true;
		TWeakPtr<SScrollBar> Bar;
		TWeakPtr<SWidget> Box;
		TWeakPtr<SWidget> Track;
		TWeakPtr<SWidget> Thumb;
	};

	struct FWatched
	{
		TWeakObjectPtr<UScrollBox> Box;
		EAcUiScrollLook Look = EAcUiScrollLook::Standard;
		/** The box's Slate widget the painter was fitted into: a rebuilt box has a new one. */
		TWeakPtr<SWidget> FittedRoot;
		TWeakPtr<SScrollBar> FittedBar;
	};

	/** SScrollBarTrack's thumb slot in its children (its own THUMB_SLOT_INDEX, protected). */
	static constexpr int32 TrackThumbSlot = 2;
	/** One cap click steps this fraction of the visible page (-1 up/left, +1 down/right). */
	static constexpr float CapStepPageFraction = 0.25f;

	static TArray<FWatched> Watched;
	static TArray<TSharedRef<FBarState>> FittedBars;
	static FTSTicker::FDelegateHandle TickerHandle;

	struct FFamilies
	{
		FName Track;
		FName Thumb;
		FName Ridges;
		FName StartCap;
		FName EndCap;
	};

	static FFamilies GetFamilies(EAcUiScrollLook Look, EOrientation Orientation)
	{
		const bool bChain = Look == EAcUiScrollLook::Chain;
		if (Orientation == Orient_Horizontal)
		{
			return bChain
				? FFamilies{TEXT("hscroll_chain_track_tile"), TEXT("hscroll_chain_thumb"), NAME_None,
					TEXT("hscroll_chain_cap_left"), TEXT("hscroll_chain_cap_right")}
				: FFamilies{TEXT("hscroll_track"), TEXT("hscroll_thumb"), TEXT("hscroll_thumb_ridges"),
					TEXT("hscroll_cap_left"), TEXT("hscroll_cap_right")};
		}
		return bChain
			? FFamilies{TEXT("scroll_chain_track_tile"), TEXT("scroll_chain_thumb"), NAME_None,
				TEXT("scroll_chain_cap_up"), TEXT("scroll_chain_cap_down")}
			: FFamilies{TEXT("scroll_track"), TEXT("scroll_thumb"), TEXT("scroll_thumb_ridges"),
				TEXT("scroll_cap_up"), TEXT("scroll_cap_down")};
	}

	static bool GetCapLengths(const FBarState& State, float& OutStartLength, float& OutEndLength)
	{
		const FFamilies Families = GetFamilies(State.Look, State.Orientation);
		const AcUiSkin::FPiece* StartPiece = AcUiSkin::Find(Families.StartCap, TEXT("ready"));
		const AcUiSkin::FPiece* EndPiece = AcUiSkin::Find(Families.EndCap, TEXT("ready"));
		if (!StartPiece || !EndPiece)
		{
			return false;
		}
		const int32 Axis = State.Orientation == Orient_Horizontal ? 0 : 1;
		OutStartLength = static_cast<float>(StartPiece->GetBoxSize()[Axis]);
		OutEndLength = static_cast<float>(EndPiece->GetBoxSize()[Axis]);
		return OutStartLength > 0.0f && OutEndLength > 0.0f;
	}

	static void StepScroll(const FBarState& State, int32 Direction)
	{
		const TSharedPtr<SScrollBar> Bar = State.Bar.Pin();
		if (!Bar || !Bar->IsNeeded())
		{
			return;
		}
		const float Thumb = Bar->ThumbSizeFraction();
		const float MaxOffset = FMath::Max(0.0f, 1.0f - Thumb);
		if (MaxOffset <= KINDA_SMALL_NUMBER)
		{
			return;
		}
		const float Step = FMath::Max(Thumb * CapStepPageFraction, KINDA_SMALL_NUMBER);
		const float NextOffset = FMath::Clamp(Bar->DistanceFromTop() + static_cast<float>(Direction) * Step,
			0.0f, MaxOffset);
		Bar->SetState(NextOffset, Thumb, true);
	}

	bool HasPieces(EAcUiScrollLook Look)
	{
		const FFamilies Families = GetFamilies(Look, Orient_Vertical);
		return AcUiSkin::Find(Families.Track) && AcUiKitSkin::HasFamily(Families.Thumb);
	}

	bool HasCapPieces(EAcUiScrollLook Look, EOrientation Orientation)
	{
		const FFamilies Families = GetFamilies(Look, Orientation);
		return AcUiKitSkin::HasFamily(Families.StartCap) && AcUiKitSkin::HasFamily(Families.EndCap);
	}

	/**
	 * The thumb in its state and, on the standard thumb, its ridges, from the painter in the thumb (laid out, after the
	 * track's ends, only while the list scrolls). Hover follows Track rather than Bar so hovering an arrow cap lights
	 * only that cap and leaves the thumb at rest.
	 */
	static int32 PaintThumb(FBarState& State, FSlateWindowElementList& OutDrawElements, int32 LayerId,
		ESlateDrawEffect Effect, const FLinearColor& Tint)
	{
		if (!State.bActive)
		{
			return LayerId;
		}
		const TSharedPtr<SScrollBar> Bar = State.Bar.Pin();
		const TSharedPtr<SWidget> Track = State.Track.Pin();
		const TSharedPtr<SWidget> Thumb = State.Thumb.Pin();
		if (!Bar || !Thumb)
		{
			return LayerId;
		}
		using AcUiKitSkin::EInteraction;
		const EInteraction Interaction = Bar->HasMouseCapture() ? EInteraction::Pressed
			: (Track && Track->IsHovered() ? EInteraction::Hover : EInteraction::Ready);
		const FFamilies Families = GetFamilies(State.Look, State.Orientation);
		const AcUiSkin::FPiece* ThumbPiece = AcUiSkin::Find(Families.Thumb, AcUiKitSkin::HeldState(Interaction));
		if (!ThumbPiece)
		{
			return LayerId;
		}
		const FGeometry& ThumbGeometry = Thumb->GetPaintSpaceGeometry();
		const FVector2f ThumbSize(ThumbGeometry.GetLocalSize());
		AcUiSkin::Draw(*ThumbPiece, OutDrawElements, LayerId, ThumbGeometry, FVector2f::ZeroVector, ThumbSize, Effect,
			Tint);
		const AcUiSkin::FPiece* Ridges = Families.Ridges.IsNone() ? nullptr : AcUiSkin::Find(Families.Ridges);
		if (!Ridges)
		{
			return LayerId;
		}
		// Whole at the thumb's middle, never stretched; left off a thumb too short to hold them clear of its ends.
		const FVector2f RidgeSize(Ridges->GetBoxSize());
		const int32 Axis = State.Orientation == Orient_Horizontal ? 0 : 1;
		if (ThumbSize[Axis] < RidgeSize[Axis] * 2.0f)
		{
			return LayerId;
		}
		AcUiSkin::Draw(*Ridges, OutDrawElements, LayerId + 1, ThumbGeometry, (ThumbSize - RidgeSize) * 0.5f, RidgeSize,
			Effect, Tint);
		return LayerId + 1;
	}

	/** A painter drawing Paint for Shared. */
	static TSharedRef<SWidget> MakePainter(const TSharedRef<FBarState>& Shared,
		int32 (*Paint)(FBarState&, FSlateWindowElementList&, int32, ESlateDrawEffect, const FLinearColor&))
	{
		return SNew(SAcUiSkinPaint)
			.Paint([Shared, Paint](const SWidget&, const FGeometry&, FSlateWindowElementList& OutDrawElements,
				int32 LayerId, ESlateDrawEffect Effect, const FLinearColor& Tint)
			{
				return Paint(*Shared, OutDrawElements, LayerId, Effect, Tint);
			});
	}

	/** The shallowest widget of Type under Root (a box's own bar sits above any bar in its content). */
	static TSharedPtr<SWidget> FindShallowest(const TSharedRef<SWidget>& Root, FName Type)
	{
		TArray<TSharedRef<SWidget>> Level{Root};
		while (!Level.IsEmpty())
		{
			TArray<TSharedRef<SWidget>> Next;
			for (const TSharedRef<SWidget>& Widget : Level)
			{
				if (Widget->GetType() == Type)
				{
					return Widget;
				}
				FChildren* Children = Widget->GetChildren();
				for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
				{
					Next.Add(Children->GetChildAt(Index));
				}
			}
			Level = MoveTemp(Next);
		}
		return nullptr;
	}

	/** Every widget of Type under Root (breadth-first). */
	static void FindAllOfType(const TSharedRef<SWidget>& Root, FName Type, TArray<TSharedRef<SWidget>>& OutMatches)
	{
		TArray<TSharedRef<SWidget>> Level{Root};
		while (!Level.IsEmpty())
		{
			TArray<TSharedRef<SWidget>> Next;
			for (const TSharedRef<SWidget>& Widget : Level)
			{
				if (Widget->GetType() == Type)
				{
					OutMatches.Add(Widget);
				}
				FChildren* Children = Widget->GetChildren();
				for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
				{
					Next.Add(Children->GetChildAt(Index));
				}
			}
			Level = MoveTemp(Next);
		}
	}

	/** Drop fitted entries whose Slate bar has been destroyed. */
	static void PruneFittedBars()
	{
		FittedBars.RemoveAllSwap([](const TSharedRef<FBarState>& Entry) { return !Entry->Bar.IsValid(); });
	}

	/** The fitted state for Bar, or null if Bar has not been fitted. */
	static TSharedPtr<FBarState> FindFittedBar(const SScrollBar& Bar)
	{
		PruneFittedBars();
		for (const TSharedRef<FBarState>& Entry : FittedBars)
		{
			if (Entry->Bar.Pin().Get() == &Bar)
			{
				return Entry;
			}
		}
		return nullptr;
	}

	/** The one widget in Slot's overlay (the track's visibility wrapper), or Slot itself. */
	static TSharedRef<SWidget> Unwrap(const TSharedRef<SWidget>& Slot)
	{
		FChildren* Children = Slot->GetChildren();
		return Slot->GetType() == TEXT("SOverlay") && Children && Children->Num() == 1 ? Children->GetChildAt(0) : Slot;
	}

	namespace
	{
		/** Clickable end cap (up/down or left/right) painted at skin density with its glow in ready/hover/held state. */
		class SAcUiScrollCap final : public SLeafWidget
		{
		public:
			SLATE_BEGIN_ARGS(SAcUiScrollCap)
				: _Direction(-1)
			{}
				SLATE_ARGUMENT(TSharedPtr<FBarState>, State)
				SLATE_ARGUMENT(int32, Direction)
			SLATE_END_ARGS()

			void Construct(const FArguments& InArgs)
			{
				State = InArgs._State;
				Direction = InArgs._Direction;
			}

			FVector2D ComputeDesiredSize(float) const override
			{
				return FVector2D::ZeroVector;
			}

			int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
				FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
				bool bParentEnabled) const override
			{
				(void)Args;
				(void)MyCullingRect;
				if (!State || !State->bActive)
				{
					return LayerId;
				}
				const TSharedPtr<SScrollBar> Bar = State->Bar.Pin();
				if (!Bar || !Bar->IsNeeded())
				{
					return LayerId;
				}
				const FFamilies Families = GetFamilies(State->Look, State->Orientation);
				const FName CapFamily = Direction < 0 ? Families.StartCap : Families.EndCap;
				using AcUiKitSkin::EInteraction;
				const bool bEnabled = ShouldBeEnabled(bParentEnabled);
				const EInteraction Interaction = AcUiKitSkin::GetInteraction(
					bEnabled, bPressed && IsHovered(), IsHovered());
				const AcUiSkin::FPiece* Piece = AcUiSkin::Find(CapFamily, AcUiKitSkin::HeldState(Interaction));
				if (!Piece)
				{
					return LayerId;
				}
				const ESlateDrawEffect Effect = bEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
				AcUiSkin::Draw(*Piece, OutDrawElements, LayerId, AllottedGeometry, FVector2f::ZeroVector,
					FVector2f(AllottedGeometry.GetLocalSize()), Effect, InWidgetStyle.GetColorAndOpacityTint());
				return LayerId;
			}

			FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
			{
				(void)MyGeometry;
				if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !State || !State->bActive)
				{
					return FReply::Unhandled();
				}
				const TSharedPtr<SScrollBar> Bar = State->Bar.Pin();
				if (!Bar || !Bar->IsNeeded())
				{
					return FReply::Unhandled();
				}
				SetPressed(true);
				StepScroll(*State, Direction);
				return FReply::Handled().CaptureMouse(AsShared());
			}

			FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
			{
				return OnMouseButtonDown(MyGeometry, MouseEvent);
			}

			FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
			{
				(void)MyGeometry;
				if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && bPressed)
				{
					SetPressed(false);
					return FReply::Handled().ReleaseMouseCapture();
				}
				return FReply::Unhandled();
			}

			void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override
			{
				(void)CaptureLostEvent;
				SetPressed(false);
			}

			void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
			{
				SLeafWidget::OnMouseEnter(MyGeometry, MouseEvent);
				Invalidate(EInvalidateWidgetReason::Paint);
			}

			void OnMouseLeave(const FPointerEvent& MouseEvent) override
			{
				SLeafWidget::OnMouseLeave(MouseEvent);
				Invalidate(EInvalidateWidgetReason::Paint);
			}

		private:
			void SetPressed(bool bNewPressed)
			{
				if (bPressed != bNewPressed)
				{
					bPressed = bNewPressed;
					Invalidate(EInvalidateWidgetReason::Paint);
				}
			}

			TSharedPtr<FBarState> State;
			int32 Direction = -1;
			bool bPressed = false;
		};

		/**
		 * Wraps SScrollBarTrack inside SScrollBar::BackgroundBorder without changing desired size: draws the full-length
		 * skin track behind, arranges the start/end arrow caps around the track while active and needed, and paints the
		 * caps above the thumb and its glow (matching ACUI's layouts). Inactive or un-needed bars arrange Track alone.
		 */
		class SAcUiScrollBarBox final : public SPanel
		{
		public:
			SLATE_BEGIN_ARGS(SAcUiScrollBarBox) {}
				SLATE_ARGUMENT(TSharedPtr<FBarState>, State)
				SLATE_ARGUMENT(TSharedPtr<SWidget>, StartCap)
				SLATE_ARGUMENT(TSharedPtr<SWidget>, Track)
				SLATE_ARGUMENT(TSharedPtr<SWidget>, EndCap)
			SLATE_END_ARGS()

			SAcUiScrollBarBox()
				: Children(this)
			{}

			void Construct(const FArguments& InArgs)
			{
				State = InArgs._State;
				StartCap = InArgs._StartCap;
				Track = InArgs._Track;
				EndCap = InArgs._EndCap;
				Children.AddSlot(MoveTemp(
					FBasicLayoutWidgetSlot::FSlotArguments(MakeUnique<FBasicLayoutWidgetSlot>())[StartCap.ToSharedRef()]));
				Children.AddSlot(MoveTemp(
					FBasicLayoutWidgetSlot::FSlotArguments(MakeUnique<FBasicLayoutWidgetSlot>())[Track.ToSharedRef()]));
				Children.AddSlot(MoveTemp(
					FBasicLayoutWidgetSlot::FSlotArguments(MakeUnique<FBasicLayoutWidgetSlot>())[EndCap.ToSharedRef()]));
			}

			FVector2D ComputeDesiredSize(float) const override
			{
				return Track.IsValid() ? Track->GetDesiredSize() : FVector2D::ZeroVector;
			}

			FChildren* GetChildren() override
			{
				return &Children;
			}

			void OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const override
			{
				if (!Track.IsValid())
				{
					return;
				}
				const FVector2D Size = AllottedGeometry.GetLocalSize();
				const TSharedPtr<SScrollBar> Bar = State ? State->Bar.Pin() : nullptr;
				float StartLen = 0.0f;
				float EndLen = 0.0f;
				const bool bHorizontal = State && State->Orientation == Orient_Horizontal;
				const float AxisLen = static_cast<float>(bHorizontal ? Size.X : Size.Y);
				const bool bShowCaps = State && State->bActive && Bar && Bar->IsNeeded() &&
					GetCapLengths(*State, StartLen, EndLen) && AxisLen >= StartLen + EndLen + 1.0f;
				if (!bShowCaps)
				{
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						Track.ToSharedRef(), Size, FSlateLayoutTransform()));
					return;
				}
				if (bHorizontal)
				{
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						StartCap.ToSharedRef(), FVector2D(StartLen, Size.Y), FSlateLayoutTransform()));
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						Track.ToSharedRef(), FVector2D(Size.X - StartLen - EndLen, Size.Y),
						FSlateLayoutTransform(FVector2f(StartLen, 0.0f))));
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						EndCap.ToSharedRef(), FVector2D(EndLen, Size.Y),
						FSlateLayoutTransform(FVector2f(static_cast<float>(Size.X) - EndLen, 0.0f))));
				}
				else
				{
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						StartCap.ToSharedRef(), FVector2D(Size.X, StartLen), FSlateLayoutTransform()));
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						Track.ToSharedRef(), FVector2D(Size.X, Size.Y - StartLen - EndLen),
						FSlateLayoutTransform(FVector2f(0.0f, StartLen))));
					ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(
						EndCap.ToSharedRef(), FVector2D(Size.X, EndLen),
						FSlateLayoutTransform(FVector2f(0.0f, static_cast<float>(Size.Y) - EndLen))));
				}
			}

			int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
				FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
				bool bParentEnabled) const override
			{
				FArrangedChildren ArrangedChildren(EVisibility::Visible);
				ArrangeChildren(AllottedGeometry, ArrangedChildren);

				const bool bEnabled = ShouldBeEnabled(bParentEnabled);
				int32 TrackLayer = LayerId;
				if (State && State->bActive)
				{
					const TSharedPtr<SScrollBar> Bar = State->Bar.Pin();
					if (Bar && Bar->IsNeeded())
					{
						const FFamilies Families = GetFamilies(State->Look, State->Orientation);
						if (const AcUiSkin::FPiece* TrackPiece = AcUiSkin::Find(Families.Track))
						{
							const ESlateDrawEffect Effect = bEnabled
								? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
							AcUiSkin::Draw(*TrackPiece, OutDrawElements, LayerId, AllottedGeometry,
								FVector2f::ZeroVector, FVector2f(AllottedGeometry.GetLocalSize()), Effect,
								InWidgetStyle.GetColorAndOpacityTint());
							TrackLayer = LayerId + 1;
						}
					}
				}

				int32 MaxLayerId = TrackLayer;
				for (int32 Index = 0; Index < ArrangedChildren.Num(); ++Index)
				{
					const FArrangedWidget& Child = ArrangedChildren[Index];
					if (Child.Widget == Track)
					{
						MaxLayerId = FMath::Max(MaxLayerId, Child.Widget->Paint(
							Args.WithNewParent(this), Child.Geometry, MyCullingRect, OutDrawElements,
							TrackLayer, InWidgetStyle, bEnabled));
					}
				}
				const int32 CapLayer = MaxLayerId + 1;
				for (int32 Index = 0; Index < ArrangedChildren.Num(); ++Index)
				{
					const FArrangedWidget& Child = ArrangedChildren[Index];
					if (Child.Widget != Track)
					{
						MaxLayerId = FMath::Max(MaxLayerId, Child.Widget->Paint(
							Args.WithNewParent(this), Child.Geometry, MyCullingRect, OutDrawElements,
							CapLayer, InWidgetStyle, bEnabled));
					}
				}
				return MaxLayerId;
			}

		private:
			TSharedPtr<FBarState> State;
			TSharedPtr<SWidget> StartCap;
			TSharedPtr<SWidget> Track;
			TSharedPtr<SWidget> EndCap;
			TPanelChildren<FBasicLayoutWidgetSlot> Children;
		};
	}

	bool Fit(const TSharedRef<SScrollBar>& Bar, EAcUiScrollLook Look)
	{
		if (const TSharedPtr<FBarState> Existing = FindFittedBar(*Bar))
		{
			const bool bChanged = Existing->Look != Look || Existing->Orientation != Bar->GetOrientation() ||
				!Existing->bActive;
			Existing->Look = Look;
			Existing->Orientation = Bar->GetOrientation();
			Existing->bActive = true;
			if (bChanged)
			{
				if (const TSharedPtr<SWidget> Box = Existing->Box.Pin())
				{
					Box->Invalidate(EInvalidateWidgetReason::Layout);
				}
			}
			return Existing->Thumb.IsValid();
		}
		const TSharedPtr<SWidget> Track = FindShallowest(Bar, TEXT("SScrollBarTrack"));
		const TSharedPtr<SWidget> TrackParent = Track ? Track->GetParentWidget() : nullptr;
		FChildren* TrackChildren = Track ? Track->GetChildren() : nullptr;
		if (!TrackParent || TrackParent->GetType() != TEXT("SBorder") || !TrackChildren ||
			TrackChildren->Num() <= TrackThumbSlot)
		{
			return false;
		}
		// The track's thumb slot is an SBorder inside a visibility overlay; its parent is SScrollBar::BackgroundBorder.
		const TSharedRef<SWidget> Thumb = Unwrap(TrackChildren->GetChildAt(TrackThumbSlot));
		if (Thumb->GetType() != TEXT("SBorder"))
		{
			return false;
		}
		const TSharedRef<FBarState> Shared = MakeShared<FBarState>();
		Shared->Look = Look;
		Shared->Orientation = Bar->GetOrientation();
		Shared->bActive = true;
		Shared->Bar = Bar;
		Shared->Track = Track;
		Shared->Thumb = Thumb;
		const TSharedRef<SWidget> StartCap = SNew(SAcUiScrollCap).State(Shared).Direction(-1);
		const TSharedRef<SWidget> EndCap = SNew(SAcUiScrollCap).State(Shared).Direction(1);
		const TSharedRef<SWidget> Box = SNew(SAcUiScrollBarBox)
			.State(Shared)
			.StartCap(StartCap)
			.Track(Track)
			.EndCap(EndCap);
		Shared->Box = Box;
		FittedBars.Add(Shared);
		StaticCastSharedPtr<SBorder>(TrackParent)->SetContent(Box);
		const TSharedRef<SBorder> ThumbBorder = StaticCastSharedRef<SBorder>(Thumb);
		ThumbBorder->SetContent(
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				ThumbBorder->GetContent()
			]
			+ SOverlay::Slot()
			[
				MakePainter(Shared, &PaintThumb)
			]);
		return true;
	}

	int32 FitUnder(const TSharedRef<SWidget>& Root, EAcUiScrollLook Look, TOptional<FVector2D> Thickness)
	{
		TArray<TSharedRef<SWidget>> Bars;
		FindAllOfType(Root, TEXT("SScrollBar"), Bars);
		int32 Count = 0;
		for (const TSharedRef<SWidget>& Widget : Bars)
		{
			const TSharedRef<SScrollBar> Bar = StaticCastSharedRef<SScrollBar>(Widget);
			if (Thickness.IsSet())
			{
				Bar->SetThickness(*Thickness);
			}
			if (Fit(Bar, Look))
			{
				++Count;
			}
		}
		return Count;
	}

	void SetActive(const SScrollBar& Bar, bool bActive)
	{
		if (const TSharedPtr<FBarState> State = FindFittedBar(Bar))
		{
			if (State->bActive != bActive)
			{
				State->bActive = bActive;
				if (const TSharedPtr<SWidget> Box = State->Box.Pin())
				{
					Box->Invalidate(EInvalidateWidgetReason::Layout);
				}
			}
		}
	}

	void SetActiveUnder(const TSharedRef<SWidget>& Root, bool bActive, TOptional<FVector2D> Thickness)
	{
		TArray<TSharedRef<SWidget>> Bars;
		FindAllOfType(Root, TEXT("SScrollBar"), Bars);
		for (const TSharedRef<SWidget>& Widget : Bars)
		{
			const TSharedRef<SScrollBar> Bar = StaticCastSharedRef<SScrollBar>(Widget);
			if (Thickness.IsSet())
			{
				Bar->SetThickness(*Thickness);
			}
			SetActive(*Bar, bActive);
		}
	}

	/** Fit Entry's box's current Slate bar with the painter, once per Slate widget. */
	static void FitWatched(FWatched& Entry)
	{
		UScrollBox* Box = Entry.Box.Get();
		const TSharedPtr<SWidget> Root = Box ? Box->GetCachedWidget() : nullptr;
		if (!Root)
		{
			return;
		}
		if (Entry.FittedRoot.Pin() == Root)
		{
			if (const TSharedPtr<SScrollBar> Bar = Entry.FittedBar.Pin())
			{
				Fit(Bar.ToSharedRef(), Entry.Look);
			}
			return;
		}
		const TSharedPtr<SWidget> BarWidget = FindShallowest(Root.ToSharedRef(), TEXT("SScrollBar"));
		Entry.FittedRoot = Root;
		Entry.FittedBar = StaticCastSharedPtr<SScrollBar>(BarWidget);
		if (const TSharedPtr<SScrollBar> Bar = Entry.FittedBar.Pin())
		{
			Fit(Bar.ToSharedRef(), Entry.Look);
		}
	}

	static bool Tick(float)
	{
		for (int32 Index = Watched.Num() - 1; Index >= 0; --Index)
		{
			if (!Watched[Index].Box.IsValid())
			{
				Watched.RemoveAtSwap(Index);
				continue;
			}
			FitWatched(Watched[Index]);
		}
		if (Watched.IsEmpty())
		{
			TickerHandle.Reset();
			return false;
		}
		return true;
	}

	void Watch(UScrollBox& ScrollBox, EAcUiScrollLook Look)
	{
		FWatched* Entry = Watched.FindByPredicate([&ScrollBox](const FWatched& Each) { return Each.Box.Get() == &ScrollBox; });
		if (!Entry)
		{
			Entry = &Watched.AddDefaulted_GetRef();
			Entry->Box = &ScrollBox;
		}
		Entry->Look = Look;
		FitWatched(*Entry);
		if (!TickerHandle.IsValid())
		{
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
		}
	}

	void Unwatch(UScrollBox& ScrollBox)
	{
		for (int32 Index = Watched.Num() - 1; Index >= 0; --Index)
		{
			if (Watched[Index].Box.Get() == &ScrollBox)
			{
				if (const TSharedPtr<SScrollBar> Bar = Watched[Index].FittedBar.Pin())
				{
					SetActive(*Bar, false);
				}
				Watched.RemoveAtSwap(Index);
			}
		}
		if (const TSharedPtr<SWidget> Root = ScrollBox.GetCachedWidget())
		{
			if (const TSharedPtr<SWidget> Bar = FindShallowest(Root.ToSharedRef(), TEXT("SScrollBar")))
			{
				SetActive(*StaticCastSharedPtr<SScrollBar>(Bar), false);
			}
		}
	}

	bool IsFitted(const SScrollBar& Bar)
	{
		const TSharedPtr<FBarState> State = FindFittedBar(Bar);
		return State.IsValid() && State->bActive && State->Thumb.IsValid();
	}

	bool IsFitted(const UScrollBox& ScrollBox)
	{
		const FWatched* Entry = Watched.FindByPredicate([&ScrollBox](const FWatched& Each) { return Each.Box.Get() == &ScrollBox; });
		const TSharedPtr<SWidget> Root = ScrollBox.GetCachedWidget();
		const TSharedPtr<SScrollBar> Bar = Entry ? Entry->FittedBar.Pin() : nullptr;
		return Entry && Root && Entry->FittedRoot.Pin() == Root && Bar.IsValid() && IsFitted(*Bar);
	}

	bool IsAnyFittedUnder(const TSharedRef<SWidget>& Root)
	{
		TArray<TSharedRef<SWidget>> Bars;
		FindAllOfType(Root, TEXT("SScrollBar"), Bars);
		for (const TSharedRef<SWidget>& Widget : Bars)
		{
			if (IsFitted(*StaticCastSharedRef<SScrollBar>(Widget)))
			{
				return true;
			}
		}
		return false;
	}

	TOptional<EAcUiScrollLook> GetFittedLook(const UScrollBox& ScrollBox)
	{
		const FWatched* Entry = Watched.FindByPredicate([&ScrollBox](const FWatched& Each) { return Each.Box.Get() == &ScrollBox; });
		const TSharedPtr<SWidget> Root = ScrollBox.GetCachedWidget();
		const TSharedPtr<SScrollBar> Bar = Entry ? Entry->FittedBar.Pin() : nullptr;
		if (!Entry || !Root || Entry->FittedRoot.Pin() != Root || !Bar.IsValid())
		{
			return {};
		}
		const TSharedPtr<FBarState> State = FindFittedBar(*Bar);
		return State.IsValid() && State->bActive && State->Thumb.IsValid() ? TOptional<EAcUiScrollLook>(State->Look)
			: TOptional<EAcUiScrollLook>();
	}

	TOptional<EAcUiScrollLook> GetFittedLookUnder(const TSharedRef<SWidget>& Root)
	{
		TArray<TSharedRef<SWidget>> Bars;
		FindAllOfType(Root, TEXT("SScrollBar"), Bars);
		for (const TSharedRef<SWidget>& Widget : Bars)
		{
			const TSharedPtr<FBarState> State = FindFittedBar(*StaticCastSharedRef<SScrollBar>(Widget));
			if (State.IsValid() && State->bActive && State->Thumb.IsValid())
			{
				return State->Look;
			}
		}
		return {};
	}
}
