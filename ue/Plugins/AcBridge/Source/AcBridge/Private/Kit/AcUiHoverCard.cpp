#include "Kit/AcUiHoverCard.h"

#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "AcUiThemeFonts.h"

#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Margin.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** Horizontal 1 px rule that fades to transparent at both ends (hover_card/spell.json head rule). */
	class SAcUiHoverCardGradientRule final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAcUiHoverCardGradientRule)
			: _Color(FLinearColor::White)
			, _FadeWidth(30.0f)
		{}
			SLATE_ARGUMENT(FLinearColor, Color)
			SLATE_ARGUMENT(float, FadeWidth)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			RuleColor = InArgs._Color;
			FadeWidth = InArgs._FadeWidth;
			SetVisibility(EVisibility::HitTestInvisible);
		}

		FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(1.0, 1.0);
		}

		int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
			bool bParentEnabled) const override
		{
			const FVector2f LocalSize = FVector2f(AllottedGeometry.GetLocalSize());
			if (LocalSize.X <= 0.0f || LocalSize.Y <= 0.0f)
			{
				return LayerId;
			}
			const FLinearColor Tint = RuleColor * InWidgetStyle.GetColorAndOpacityTint();
			const FLinearColor Clear(Tint.R, Tint.G, Tint.B, 0.0f);
			const float Fade = FMath::Clamp(FadeWidth, 0.0f, LocalSize.X * 0.45f);
			TArray<FSlateGradientStop> Stops;
			Stops.Reserve(4);
			Stops.Emplace(FVector2f(0.0f, 0.0f), Clear);
			Stops.Emplace(FVector2f(Fade, 0.0f), Tint);
			Stops.Emplace(FVector2f(LocalSize.X - Fade, 0.0f), Tint);
			Stops.Emplace(FVector2f(LocalSize.X, 0.0f), Clear);
			FSlateDrawElement::MakeGradient(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(),
				MoveTemp(Stops), Orient_Vertical, ESlateDrawEffect::None);
			return LayerId + 1;
		}

	private:
		FLinearColor RuleColor = FLinearColor::White;
		float FadeWidth = 30.0f;
	};

	/** Resolved theme colours, fonts and scaled metrics for one hover card build. */
	struct FCardStyle
	{
		const FAcUiResolvedTheme* Theme = nullptr;
		const FAcUiThemeHoverCardLayout* Layout = nullptr;
		bool bHighContrast = false;
		float TextScale = 1.0f;
		float CardWidth = 351.0f;
		float SideMargin = 14.0f;
		float VerticalPadding = 12.0f;
		float HeadGap = 10.0f;
		float RuleGap = 9.0f;
		float RuleFadeWidth = 30.0f;
		float InnerWidth = 323.0f;
		float RowHeight = 23.0f;
		float LargeRowHeight = 27.0f;
		float IconSize = 37.0f;
		float SmallIconSize = 18.0f;
		float FigureCellHeight = 52.0f;
		float FigureCellGap = 6.0f;
		float ProtectionColumnGap = 10.0f;
		float RatingCellHeight = 42.0f;
		float CellGap = 4.0f;
		float TagGap = 4.0f;
		float TagPaddingX = 7.0f;
		float TagPaddingY = 2.0f;
		float ManaBarHeight = 5.0f;
		float ColumnGap = 14.0f;
		FLinearColor Text;
		FLinearColor Muted;
		FLinearColor Accent;
		FLinearColor Positive;
		FLinearColor Negative;
		FLinearColor Info;
		FLinearColor Warning;
		FLinearColor ManaFill;
		FLinearColor HeadRule;
		FLinearColor SectionRule;
		FLinearColor CellFill;
		FLinearColor CellEdge;
		FLinearColor TagFill;
		FLinearColor TagEdge;
		FLinearColor ManaTrack;
		FLinearColor IconEdge;
		FLinearColor ShadowColor;
		/** #8750: the inset a hot row's band reaches past the card's inner width, each side. */
		float BandInset = 4.0f;
		FSlateFontInfo TitleFont;
		FSlateFontInfo SubtitleFont;
		FSlateFontInfo BodyFont;
		FSlateFontInfo BodyBoldFont;
		FSlateFontInfo SectionFont;
		FSlateFontInfo LargeValueFont;
		FSlateFontInfo RatingValueFont;
		FSlateFontInfo RatingLabelFont;
		FSlateFontInfo TagFont;
		FSlateFontInfo SmallNoteFont;
	};
}

static bool EqualArt(const FAcUiItemArt& A, const FAcUiItemArt& B)
{
	return A.Backdrop == B.Backdrop && A.Effect == B.Effect && A.EffectMaterial == B.EffectMaterial &&
		A.Underlay == B.Underlay && A.Base == B.Base && A.Overlay == B.Overlay &&
		A.bMissingBase == B.bMissingBase && A.bLoadingBase == B.bLoadingBase &&
		A.BackdropColor == B.BackdropColor && FMath::IsNearlyEqual(A.EffectScale, B.EffectScale);
}

static bool EqualTextArray(const TArray<FText>& A, const TArray<FText>& B)
{
	if (A.Num() != B.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < A.Num(); ++Index)
	{
		if (!A[Index].EqualTo(B[Index]))
		{
			return false;
		}
	}
	return true;
}

bool FAcUiHoverCardSpellRow::operator==(const FAcUiHoverCardSpellRow& Other) const
{
	return Icon == Other.Icon && IconRim == Other.IconRim && bNameMuted == Other.bNameMuted &&
		Name.EqualTo(Other.Name) && RightNote.EqualTo(Other.RightNote) &&
		SpellCard.IsValid() == Other.SpellCard.IsValid() && (!SpellCard.IsValid() || *SpellCard == *Other.SpellCard);
}

bool FAcUiHoverCardData::operator==(const FAcUiHoverCardData& Other) const
{
	return EqualArt(HeadIcon, Other.HeadIcon) &&
		Title.EqualTo(Other.Title) && TitleColorToken == Other.TitleColorToken &&
		Subtitle.EqualTo(Other.Subtitle) && TradeRows == Other.TradeRows &&
		FigureCellsTitle.EqualTo(Other.FigureCellsTitle) && FigureCells == Other.FigureCells &&
		MainFigures == Other.MainFigures && Protections == Other.Protections &&
		Ratings == Other.Ratings && Properties == Other.Properties &&
		EqualTextArray(Tags, Other.Tags) && SpellcraftText.EqualTo(Other.SpellcraftText) &&
		Spells == Other.Spells && SpellsMoreNote.EqualTo(Other.SpellsMoreNote) &&
		bHasMana == Other.bHasMana && CurrentMana == Other.CurrentMana && MaxMana == Other.MaxMana &&
		ManaValueText.EqualTo(Other.ManaValueText) && ManaCostLine.EqualTo(Other.ManaCostLine) &&
		ManaWarning.EqualTo(Other.ManaWarning) && CooldownLine.EqualTo(Other.CooldownLine) &&
		Requires == Other.Requires && ActiveEnchantmentCount == Other.ActiveEnchantmentCount &&
		EnchantmentsSummary.EqualTo(Other.EnchantmentsSummary) && EnchantmentsNote.EqualTo(Other.EnchantmentsNote) &&
		EnchantmentsTone == Other.EnchantmentsTone && Enchantments == Other.Enchantments &&
		HeldItemId == Other.HeldItemId && bEnchantmentsWindow == Other.bEnchantmentsWindow &&
		BodyNotes == Other.BodyNotes && MaxBodyLines == Other.MaxBodyLines &&
		bShowFoot == Other.bShowFoot && ValueText.EqualTo(Other.ValueText) && BurdenText.EqualTo(Other.BurdenText) &&
		AvailableRoom.Equals(Other.AvailableRoom, 0.5);
}

static FCardStyle ResolveCardStyle()
{
	FCardStyle Style;
	const FAcUiResolvedTheme& Theme = AcUiTheme::Get();
	const FAcUiThemeHoverCardLayout& Layout = Theme.Refs.HoverCardLayout;
	const bool bHighContrast = AcUiPresentation::IsHighContrast();
	const float TextScale = FMath::Max(0.1f, AcUiPresentation::GetTextScale());
	const FString FontDir = AcUiThemeFonts::FontDirectory();

	Style.Theme = &Theme;
	Style.Layout = &Layout;
	Style.bHighContrast = bHighContrast;
	Style.TextScale = TextScale;
	Style.CardWidth = FMath::Max(160.0f, Layout.Width) * TextScale;
	Style.SideMargin = FMath::Max(4.0f, Layout.SideMargin) * TextScale;
	Style.VerticalPadding = FMath::Max(2.0f, Layout.VerticalPadding) * TextScale;
	Style.HeadGap = FMath::Max(2.0f, Layout.HeadGap) * TextScale;
	Style.RuleGap = FMath::Max(2.0f, Layout.RuleGap) * TextScale;
	Style.RuleFadeWidth = FMath::Max(0.0f, Layout.RuleFadeWidth) * TextScale;
	Style.InnerWidth = FMath::Max(80.0f, Style.CardWidth - 2.0f * Style.SideMargin);
	Style.RowHeight = FMath::Max(14.0f, Layout.RowHeight) * TextScale;
	Style.LargeRowHeight = FMath::Max(Style.RowHeight, Layout.LargeRowHeight * TextScale);
	Style.IconSize = FMath::Max(16.0f, Layout.IconSize) * TextScale;
	Style.SmallIconSize = FMath::Max(12.0f, Layout.SmallIconSize) * TextScale;
	Style.FigureCellHeight = FMath::Max(28.0f, Layout.FigureCellHeight) * TextScale;
	Style.FigureCellGap = FMath::Max(1.0f, Layout.FigureCellGap) * TextScale;
	Style.ProtectionColumnGap = FMath::Max(2.0f, Layout.ProtectionColumnGap) * TextScale;
	Style.RatingCellHeight = FMath::Max(24.0f, Layout.RatingCellHeight) * TextScale;
	Style.CellGap = FMath::Max(1.0f, Layout.CellGap) * TextScale;
	Style.TagGap = FMath::Max(1.0f, Layout.TagGap) * TextScale;
	Style.TagPaddingX = FMath::Max(2.0f, Layout.TagPaddingX) * TextScale;
	Style.TagPaddingY = FMath::Max(1.0f, Layout.TagPaddingY) * TextScale;
	Style.ManaBarHeight = FMath::Max(2.0f, Layout.ManaBarHeight) * TextScale;
	Style.ColumnGap = FMath::Max(4.0f, Layout.ColumnGap) * TextScale;
	Style.BandInset = FMath::Min(4.0f * TextScale, Style.SideMargin);

	Style.Text = Theme.Get(FName(TEXT("color.text")), bHighContrast);
	Style.Muted = Theme.Get(FName(TEXT("color.textMuted")), bHighContrast);
	Style.Accent = Theme.Get(FName(TEXT("color.accent")), bHighContrast);
	Style.Positive = Theme.Get(FName(TEXT("color.positive")), bHighContrast);
	Style.Negative = Theme.Get(FName(TEXT("color.negative")), bHighContrast);
	Style.Info = Theme.Get(FName(TEXT("color.info")), bHighContrast);
	Style.Warning = Theme.Get(FName(TEXT("color.warning")), bHighContrast);
	Style.ManaFill = Theme.Get(FName(TEXT("meter.mana")), bHighContrast);
	Style.HeadRule = Theme.Get(FName(TEXT("hoverCard.headRule")), bHighContrast);
	Style.SectionRule = Theme.Get(FName(TEXT("hoverCard.sectionRule")), bHighContrast);
	Style.CellFill = Theme.Get(FName(TEXT("hoverCard.cellFill")), bHighContrast);
	Style.CellEdge = Theme.Get(FName(TEXT("hoverCard.cellEdge")), bHighContrast);
	Style.TagFill = Theme.Get(FName(TEXT("hoverCard.tagFill")), bHighContrast);
	Style.TagEdge = Theme.Get(FName(TEXT("hoverCard.tagEdge")), bHighContrast);
	Style.ManaTrack = Theme.Get(FName(TEXT("hoverCard.manaTrack")), bHighContrast);
	Style.IconEdge = Theme.Get(FName(TEXT("hoverCard.iconEdge")), bHighContrast);
	Style.ShadowColor = FLinearColor(0.0f, 0.0f, 0.0f, FMath::Clamp(Layout.TextShadowAlpha, 0.0f, 1.0f));

	const auto MakeFont = [&Theme, TextScale, &FontDir](float PointSize, const TCHAR* Weight)
	{
		return AcUiThemeFonts::MakeFont(Theme.Refs.Face, AcUiThemeFonts::ESlot::Functional,
			PointSize, TextScale, Weight, 0, FontDir);
	};
	Style.TitleFont = MakeFont(Layout.TitleSize, TEXT("Bold"));
	Style.SubtitleFont = MakeFont(Layout.SubtitleSize, TEXT("Regular"));
	Style.BodyFont = MakeFont(Layout.BodySize, TEXT("Regular"));
	Style.BodyBoldFont = MakeFont(Layout.BodySize, TEXT("Bold"));
	Style.SectionFont = MakeFont(Layout.SectionTitleSize, TEXT("Bold"));
	Style.LargeValueFont = MakeFont(Layout.LargeValueSize, TEXT("Bold"));
	Style.RatingValueFont = MakeFont(Layout.RatingValueSize, TEXT("Bold"));
	Style.RatingLabelFont = MakeFont(Layout.RatingLabelSize, TEXT("Regular"));
	Style.TagFont = MakeFont(Layout.TagSize, TEXT("Bold"));
	Style.SmallNoteFont = MakeFont(Layout.SmallNoteSize, TEXT("Regular"));
	return Style;
}

static FLinearColor ColorForTone(const FCardStyle& Style, EAcUiTone Tone)
{
	switch (Tone)
	{
	case EAcUiTone::Muted: return Style.Muted;
	case EAcUiTone::Accent: return Style.Accent;
	case EAcUiTone::Warning: return Style.Warning;
	case EAcUiTone::Positive: return Style.Positive;
	case EAcUiTone::Negative: return Style.Negative;
	case EAcUiTone::Normal:
	default:
		return Style.Text;
	}
}

static TSharedPtr<FSlateBrush> MakeSolidBrush(TArray<TSharedPtr<FSlateBrush>>& OutBrushes, const FLinearColor& Fill,
	const FLinearColor& Edge, float EdgeWidth)
{
	TSharedRef<FSlateBrush> Brush = MakeShared<FSlateBrush>();
	Brush->DrawAs = EdgeWidth > 0.0f ? ESlateBrushDrawType::RoundedBox : ESlateBrushDrawType::Box;
	Brush->TintColor = FSlateColor(Fill);
	if (EdgeWidth > 0.0f)
	{
		Brush->OutlineSettings.Color = FSlateColor(Edge);
		Brush->OutlineSettings.Width = EdgeWidth;
		Brush->OutlineSettings.CornerRadii = FVector4(0.0f, 0.0f, 0.0f, 0.0f);
		Brush->OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	}
	OutBrushes.Add(Brush);
	return Brush;
}

static TSharedPtr<FSlateBrush> MakeTextureBrush(TArray<TSharedPtr<FSlateBrush>>& OutBrushes, UObject* Resource,
	float Side)
{
	TSharedRef<FSlateBrush> Brush = MakeShared<FSlateBrush>();
	Brush->DrawAs = ESlateBrushDrawType::Image;
	Brush->ImageSize = FVector2D(Side, Side);
	Brush->SetResourceObject(Resource);
	OutBrushes.Add(Brush);
	return Brush;
}

static TSharedRef<STextBlock> MakeCardText(const FCardStyle& Style, const FText& Text, const FSlateFontInfo& Font,
	const FLinearColor& Color, bool bEllipsis = true)
{
	return SNew(STextBlock)
		.Text(Text)
		.Font(Font)
		.ColorAndOpacity(FSlateColor(Color))
		.ShadowOffset(FVector2D(1.0, 1.0))
		.ShadowColorAndOpacity(Style.ShadowColor)
		.OverflowPolicy(bEllipsis ? ETextOverflowPolicy::Ellipsis : ETextOverflowPolicy::Clip);
}

static int32 CountSingleWordLines(const FString& Word, float MaxWidth, const FSlateFontInfo& Font,
	const TSharedRef<FSlateFontMeasure>& Measure, FString& OutLastLine)
{
	if (Word.IsEmpty() || Measure->Measure(Word, Font).X <= MaxWidth)
	{
		OutLastLine = Word;
		return 1;
	}
	int32 Lines = 0;
	int32 Start = 0;
	while (Start < Word.Len())
	{
		int32 Low = 1;
		int32 High = Word.Len() - Start;
		while (Low < High)
		{
			const int32 Mid = (Low + High + 1) / 2;
			if (Measure->Measure(Word.Mid(Start, Mid), Font).X <= MaxWidth)
			{
				Low = Mid;
			}
			else
			{
				High = Mid - 1;
			}
		}
		OutLastLine = Word.Mid(Start, Low);
		Start += Low;
		++Lines;
	}
	return FMath::Max(1, Lines);
}

static int32 CountWrappedLines(const FString& Text, float MaxWidth, const FSlateFontInfo& Font,
	const TSharedRef<FSlateFontMeasure>& Measure)
{
	if (Text.IsEmpty() || MaxWidth <= 1.0f)
	{
		return 0;
	}
	int32 TotalLines = 0;
	TArray<FString> Paragraphs;
	Text.ParseIntoArray(Paragraphs, TEXT("\n"), false);
	for (const FString& Paragraph : Paragraphs)
	{
		if (Paragraph.IsEmpty())
		{
			++TotalLines;
			continue;
		}
		TArray<FString> Words;
		Paragraph.ParseIntoArray(Words, TEXT(" "), true);
		if (Words.IsEmpty())
		{
			++TotalLines;
			continue;
		}
		FString Current;
		int32 ParaLines = CountSingleWordLines(Words[0], MaxWidth, Font, Measure, Current);
		for (int32 Index = 1; Index < Words.Num(); ++Index)
		{
			const FString Candidate = Current + TEXT(" ") + Words[Index];
			if (Measure->Measure(Candidate, Font).X <= MaxWidth)
			{
				Current = Candidate;
			}
			else
			{
				ParaLines += CountSingleWordLines(Words[Index], MaxWidth, Font, Measure, Current);
			}
		}
		TotalLines += ParaLines;
	}
	return TotalLines;
}

FText AcUiHoverCard::ShortenToLines(const FText& Text, int32 MaxLines, float MaxWidth, const FSlateFontInfo& Font)
{
	if (MaxLines <= 0 || MaxWidth <= 1.0f || Text.IsEmpty() ||
		!FSlateApplication::IsInitialized() || FSlateApplication::Get().GetRenderer() == nullptr)
	{
		return Text;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FString Source = Text.ToString().TrimStartAndEnd();
	if (CountWrappedLines(Source, MaxWidth, Font, Measure) <= MaxLines)
	{
		return Text;
	}
	const auto BuildPrefix = [&Source](int32 Len) -> FString
	{
		FString Prefix = Source.Left(Len).TrimEnd();
		int32 SpaceIndex = INDEX_NONE;
		if (Len < Source.Len() && !FChar::IsWhitespace(Source[Len]) &&
			Prefix.FindLastChar(TEXT(' '), SpaceIndex) && SpaceIndex > 0)
		{
			Prefix.LeftInline(SpaceIndex);
			Prefix.TrimEndInline();
		}
		return Prefix;
	};
	// Binary search the longest prefix that fits in MaxLines with "...".
	int32 Low = 0;
	int32 High = Source.Len();
	while (Low < High)
	{
		const int32 Mid = (Low + High + 1) / 2;
		const FString Candidate = BuildPrefix(Mid) + TEXT("...");
		if (CountWrappedLines(Candidate, MaxWidth, Font, Measure) <= MaxLines)
		{
			Low = Mid;
		}
		else
		{
			High = Mid - 1;
		}
	}
	FString Best = BuildPrefix(Low);
	if (Best.IsEmpty())
	{
		// Single over-wide word with no space before the cut: fit as many characters as possible.
		int32 CharLow = 0;
		int32 CharHigh = Source.Len();
		while (CharLow < CharHigh)
		{
			const int32 Mid = (CharLow + CharHigh + 1) / 2;
			if (CountWrappedLines(Source.Left(Mid) + TEXT("..."), MaxWidth, Font, Measure) <= MaxLines)
			{
				CharLow = Mid;
			}
			else
			{
				CharHigh = Mid - 1;
			}
		}
		Best = Source.Left(FMath::Max(1, CharLow));
	}
	return FText::FromString(Best + TEXT("..."));
}

static TSharedRef<SWidget> BuildIconArt(const FCardStyle& Style, const FAcUiItemArt& Art, float IconSide,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SOverlay> Layers = SNew(SOverlay);
	const auto AddTextureLayer = [&](UTexture2D* Texture, float Side)
	{
		if (Texture != nullptr)
		{
			const TSharedPtr<FSlateBrush> Brush = MakeTextureBrush(OutBrushes, Texture, Side);
			Layers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(Side).HeightOverride(Side)
				[
					SNew(SImage).Image(Brush.Get())
				]
			];
		}
	};

	if (Art.Backdrop != nullptr)
	{
		AddTextureLayer(Art.Backdrop, IconSide);
	}
	else if (Art.BackdropColor.A > 0.0f)
	{
		const TSharedPtr<FSlateBrush> Fill = MakeSolidBrush(OutBrushes, Art.BackdropColor, FLinearColor::Transparent, 0.0f);
		Layers->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SBorder).BorderImage(Fill.Get()).Padding(0.0f)
		];
	}
	AddTextureLayer(Art.Underlay, IconSide);
	if (Art.EffectMaterial != nullptr)
	{
		const float EffectSide = IconSide * FMath::Max(1.0f, Art.EffectScale);
		const TSharedPtr<FSlateBrush> Rim = MakeTextureBrush(OutBrushes, Art.EffectMaterial, EffectSide);
		Layers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(EffectSide).HeightOverride(EffectSide)
			[
				SNew(SImage).Image(Rim.Get())
			]
		];
	}
	else if (Art.Effect != nullptr)
	{
		AddTextureLayer(Art.Effect, IconSide);
	}
	AddTextureLayer(Art.Base, IconSide);
	AddTextureLayer(Art.Overlay, IconSide);

	const float PlateSide = IconSide + 2.0f;
	const TSharedPtr<FSlateBrush> PlateBrush = MakeSolidBrush(OutBrushes, FLinearColor::Transparent,
		Style.IconEdge, 1.0f);
	return SNew(SBox)
		.WidthOverride(PlateSide)
		.HeightOverride(PlateSide)
		[
			SNew(SBorder)
			.BorderImage(PlateBrush.Get())
			.Padding(FMargin(1.0f))
			[
				SNew(SBox)
				.WidthOverride(IconSide)
				.HeightOverride(IconSide)
				.Clipping(EWidgetClipping::ClipToBounds)
				[
					Layers
				]
			]
		];
}

static TSharedRef<SWidget> BuildRule(const FCardStyle& Style, bool bHeadRule,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const float Gap = Style.RuleGap;
	if (bHeadRule)
	{
		return SNew(SBox)
			.Padding(FMargin(0.0f, Gap, 0.0f, Gap))
			[
				SNew(SAcUiHoverCardGradientRule)
				.Color(Style.HeadRule)
				.FadeWidth(Style.RuleFadeWidth)
			];
	}
	const TSharedPtr<FSlateBrush> RuleBrush = MakeSolidBrush(OutBrushes, Style.SectionRule,
		FLinearColor::Transparent, 0.0f);
	return SNew(SBox)
		.Padding(FMargin(0.0f, Gap, 0.0f, Gap))
		[
			SNew(SBox)
			.HeightOverride(1.0f)
			[
				SNew(SBorder)
				.BorderImage(RuleBrush.Get())
				.Padding(0.0f)
			]
		];
}

static TSharedRef<SWidget> BuildSectionHeader(const FCardStyle& Style, const FText& Title,
	const FText& RightMeta = FText::GetEmpty())
{
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)
	[
		MakeCardText(Style, Title, Style.SectionFont, Style.Accent)
	];
	if (!RightMeta.IsEmpty())
	{
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f * Style.TextScale, 0.0f, 0.0f, 0.0f))
		[
			MakeCardText(Style, RightMeta, Style.SubtitleFont, Style.Muted)
		];
	}
	return SNew(SBox)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f * Style.TextScale))
		[
			Row
		];
}

static TSharedRef<SWidget> BuildKeyValueRow(const FCardStyle& Style, const FAcUiHoverCardRow& RowData,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const float MinHeight = RowData.bLargeValue ? Style.LargeRowHeight : Style.RowHeight;
	if (RowData.bStandalone || RowData.Value.IsEmpty())
	{
		const FLinearColor Color = ColorForTone(Style, RowData.Tone);
		const TSharedRef<STextBlock> Block = MakeCardText(Style, RowData.Label, Style.BodyFont, Color, false);
		Block->SetAutoWrapText(true);
		Block->SetWrapTextAt(Style.InnerWidth);
		return SNew(SBox)
			.MinDesiredHeight(Style.RowHeight)
			.VAlign(VAlign_Center)
			[
				Block
			];
	}
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	if (RowData.Icon != nullptr)
	{
		const float IconSide = Style.SmallIconSize;
		const TSharedPtr<FSlateBrush> Brush = MakeTextureBrush(OutBrushes, RowData.Icon, IconSide);
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f * Style.TextScale, 0.0f))
		[
			SNew(SBox).WidthOverride(IconSide).HeightOverride(IconSide)
			[
				SNew(SImage).Image(Brush.Get())
			]
		];
	}
	const float LabelGap = 8.0f * Style.TextScale;
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, LabelGap, 0.0f))
	[
		MakeCardText(Style, RowData.Label, Style.BodyFont, Style.Muted)
	];
	// #8827: a value too long for the room the label leaves wraps under itself, right-aligned, rather than
	// losing its end to "...". The room is measured, not left to AutoWrapText: the card is measured before
	// it has a width to wrap at.
	const FSlateFontInfo& ValueFont = RowData.bLargeValue ? Style.LargeValueFont : Style.BodyBoldFont;
	const TSharedRef<STextBlock> ValueBlock = MakeCardText(Style, RowData.Value, ValueFont,
		ColorForTone(Style, RowData.Tone), false);
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer() != nullptr)
	{
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		float Room = Style.InnerWidth - Measure->Measure(RowData.Label, Style.BodyFont).X - LabelGap;
		if (RowData.Icon != nullptr)
		{
			Room -= Style.SmallIconSize + 6.0f * Style.TextScale;
		}
		ValueBlock->SetWrapTextAt(FMath::Max(40.0f * Style.TextScale, Room - 1.0f));
		ValueBlock->SetJustification(ETextJustify::Right);
	}
	Row->AddSlot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
	[
		ValueBlock
	];
	return SNew(SBox)
		.MinDesiredHeight(MinHeight)
		[
			Row
		];
}

static TSharedRef<SWidget> BuildCellPlate(const FCardStyle& Style, const FAcUiHoverCardCell& Cell,
	const FSlateFontInfo& ValueFont, float Height, TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedPtr<FSlateBrush> Plate = MakeSolidBrush(OutBrushes, Style.CellFill, Style.CellEdge, 1.0f);
	const TSharedRef<STextBlock> ValueText = MakeCardText(Style, Cell.Value, ValueFont,
		ColorForTone(Style, Cell.ValueTone));
	ValueText->SetJustification(ETextJustify::Center);
	const TSharedRef<STextBlock> LabelText = MakeCardText(Style, Cell.Label, Style.RatingLabelFont, Style.Muted);
	LabelText->SetJustification(ETextJustify::Center);
	return SNew(SBox)
		.HeightOverride(Height)
		[
			SNew(SBorder)
			.BorderImage(Plate.Get())
			.Padding(FMargin(4.0f * Style.TextScale, 2.0f * Style.TextScale))
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Fill)
				[
					ValueText
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Fill)
				[
					LabelText
				]
			]
		];
}

static TSharedRef<SWidget> BuildProtectionCell(const FCardStyle& Style, const FAcUiHoverCardProtection& Prot,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	if (Prot.Icon != nullptr)
	{
		const TSharedPtr<FSlateBrush> Brush = MakeTextureBrush(OutBrushes, Prot.Icon, Style.SmallIconSize);
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 5.0f * Style.TextScale, 0.0f))
		[
			SNew(SBox).WidthOverride(Style.SmallIconSize).HeightOverride(Style.SmallIconSize)
			[
				SNew(SImage).Image(Brush.Get())
			]
		];
	}
	Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f * Style.TextScale, 0.0f))
	[
		MakeCardText(Style, Prot.RatingWord, Style.SubtitleFont, ColorForTone(Style, Prot.WordTone))
	];
	Row->AddSlot().AutoWidth().VAlign(VAlign_Center)
	[
		MakeCardText(Style, Prot.ValueText, Style.BodyBoldFont, ColorForTone(Style, Prot.ValueTone))
	];
	return SNew(SBox)
		.MinDesiredHeight(Style.RowHeight)
		[
			Row
		];
}

namespace
{
	struct FCardSection
	{
		TSharedRef<SWidget> Widget;
		bool bIsHead = false;
		bool bIsFoot = false;
	};
}

static constexpr int32 MaxSubtitleLines = 3;

static TSharedRef<SWidget> BuildHeadSection(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const bool bHasIcon = Data.HeadIcon.Base != nullptr || Data.HeadIcon.Backdrop != nullptr ||
		Data.HeadIcon.BackdropColor.A > 0.0f;
	const float PlateTotal = Style.IconSize + 2.0f;
	const float HeadGap = Style.HeadGap;
	const float TextWidth = bHasIcon ? FMath::Max(60.0f, Style.InnerWidth - PlateTotal - HeadGap) : Style.InnerWidth;

	FLinearColor TitleColor = Style.Accent;
	if (!Data.TitleColorToken.IsNone())
	{
		if (const FLinearColor* Resolved = Style.Theme->Find(Data.TitleColorToken, Style.bHighContrast))
		{
			TitleColor = *Resolved;
		}
	}
	const FText ShortTitle = AcUiHoverCard::ShortenToLines(Data.Title, 2, TextWidth, Style.TitleFont);
	const TSharedRef<STextBlock> TitleBlock = MakeCardText(Style, ShortTitle, Style.TitleFont, TitleColor, false);
	TitleBlock->SetAutoWrapText(true);
	TitleBlock->SetWrapTextAt(TextWidth);

	const TSharedRef<SVerticalBox> TitleCol = SNew(SVerticalBox);
	TitleCol->AddSlot().AutoHeight()[TitleBlock];
	if (!Data.Subtitle.IsEmpty())
	{
		// #8827: the muted line wraps (a weapon's kind, damage types, material and workmanship need two lines
		// on a narrow card) rather than cutting its end; only past three lines is it shortened.
		const FText ShortSubtitle = AcUiHoverCard::ShortenToLines(Data.Subtitle, MaxSubtitleLines, TextWidth,
			Style.SubtitleFont);
		const TSharedRef<STextBlock> SubtitleBlock = MakeCardText(Style, ShortSubtitle, Style.SubtitleFont,
			Style.Muted, false);
		SubtitleBlock->SetAutoWrapText(true);
		SubtitleBlock->SetWrapTextAt(TextWidth);
		TitleCol->AddSlot().AutoHeight().Padding(FMargin(0.0f, 1.0f * Style.TextScale, 0.0f, 0.0f))
		[
			SubtitleBlock
		];
	}

	const TSharedRef<SHorizontalBox> HeadRow = SNew(SHorizontalBox);
	if (bHasIcon)
	{
		HeadRow->AddSlot().AutoWidth().VAlign(VAlign_Top).Padding(FMargin(0.0f, 1.0f * Style.TextScale, HeadGap, 0.0f))
		[
			BuildIconArt(Style, Data.HeadIcon, Style.IconSize, OutBrushes)
		];
	}
	HeadRow->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)[TitleCol];
	return HeadRow;
}

static TSharedRef<SWidget> BuildMainFiguresSection(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (!Data.FigureCells.IsEmpty())
	{
		if (!Data.FigureCellsTitle.IsEmpty())
		{
			Box->AddSlot().AutoHeight()[BuildSectionHeader(Style, Data.FigureCellsTitle)];
		}
		const TSharedRef<SHorizontalBox> CellRow = SNew(SHorizontalBox);
		const float CellGap = Style.FigureCellGap;
		const float CellHeight = Style.FigureCellHeight;
		for (int32 Index = 0; Index < Data.FigureCells.Num(); ++Index)
		{
			CellRow->AddSlot().FillWidth(1.0f)
				.Padding(FMargin(Index > 0 ? CellGap : 0.0f, 0.0f, 0.0f, 0.0f))
			[
				BuildCellPlate(Style, Data.FigureCells[Index], Style.LargeValueFont, CellHeight, OutBrushes)
			];
		}
		Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, 0.0f, 0.0f,
			Data.MainFigures.IsEmpty() ? 0.0f : 6.0f * Style.TextScale))
		[
			CellRow
		];
	}
	for (const FAcUiHoverCardRow& Row : Data.MainFigures)
	{
		Box->AddSlot().AutoHeight()[BuildKeyValueRow(Style, Row, OutBrushes)];
	}
	return Box;
}

static TSharedRef<SWidget> BuildProtectionsSection(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	const int32 Rows = FMath::DivideAndRoundUp(Data.Protections.Num(), 2);
	const float ColGap = Style.ProtectionColumnGap;
	for (int32 RowIndex = 0; RowIndex < Rows; ++RowIndex)
	{
		const int32 LeftIndex = RowIndex;
		const int32 RightIndex = RowIndex + Rows;
		const TSharedRef<SHorizontalBox> PairRow = SNew(SHorizontalBox);
		PairRow->AddSlot().FillWidth(1.0f).Padding(FMargin(0.0f, 0.0f, ColGap * 0.5f, 0.0f))
		[
			BuildProtectionCell(Style, Data.Protections[LeftIndex], OutBrushes)
		];
		if (Data.Protections.IsValidIndex(RightIndex))
		{
			PairRow->AddSlot().FillWidth(1.0f).Padding(FMargin(ColGap * 0.5f, 0.0f, 0.0f, 0.0f))
			[
				BuildProtectionCell(Style, Data.Protections[RightIndex], OutBrushes)
			];
		}
		else
		{
			PairRow->AddSlot().FillWidth(1.0f)[SNew(SSpacer)];
		}
		Box->AddSlot().AutoHeight()[PairRow];
	}
	return Box;
}

static TSharedRef<SWidget> BuildRatingsSection(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight()[BuildSectionHeader(Style, NSLOCTEXT("MattekarHoverCard", "SectionRatings", "Ratings"))];
	static constexpr int32 RatingsPerRow = 4;
	const float CellGap = Style.CellGap;
	const int32 RowCount = FMath::DivideAndRoundUp(Data.Ratings.Num(), RatingsPerRow);
	for (int32 RowIndex = 0; RowIndex < RowCount; ++RowIndex)
	{
		const TSharedRef<SHorizontalBox> GridRow = SNew(SHorizontalBox);
		for (int32 Col = 0; Col < RatingsPerRow; ++Col)
		{
			const int32 RatingIndex = RowIndex * RatingsPerRow + Col;
			const FMargin Pad(Col > 0 ? CellGap : 0.0f, RowIndex > 0 ? CellGap : 0.0f, 0.0f, 0.0f);
			if (Data.Ratings.IsValidIndex(RatingIndex))
			{
				GridRow->AddSlot().FillWidth(1.0f).Padding(Pad)
				[
					BuildCellPlate(Style, Data.Ratings[RatingIndex], Style.RatingValueFont,
						Style.RatingCellHeight, OutBrushes)
				];
			}
			else
			{
				GridRow->AddSlot().FillWidth(1.0f).Padding(Pad)[SNew(SSpacer)];
			}
		}
		Box->AddSlot().AutoHeight()[GridRow];
	}
	return Box;
}

static TSharedRef<SWidget> BuildTagsSection(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedPtr<FSlateBrush> TagBrush = MakeSolidBrush(OutBrushes, Style.TagFill, Style.TagEdge, 1.0f);
	const float TagGap = Style.TagGap;
	const float TagPadX = Style.TagPaddingX;
	const float TagPadY = Style.TagPaddingY;
	const TSharedRef<SWrapBox> Wrap = SNew(SWrapBox)
		.PreferredSize(Style.InnerWidth)
		.InnerSlotPadding(FVector2D(TagGap, TagGap));
	for (const FText& Tag : Data.Tags)
	{
		Wrap->AddSlot()
		[
			SNew(SBox)
			.MaxDesiredWidth(Style.InnerWidth)
			[
				SNew(SBorder)
				.BorderImage(TagBrush.Get())
				.Padding(FMargin(TagPadX, TagPadY))
				[
					MakeCardText(Style, Tag, Style.TagFont, Style.Accent)
				]
			]
		];
	}
	return Wrap;
}

/**
 * #8750: Content on a band a held card lights while the pointer rests on it (clear until then). The band reaches
 * BandInset past the row each side, into the card's margin, and lays out at the row's own size.
 */
static TSharedRef<SWidget> MakeBandRow(const FCardStyle& Style, const TSharedRef<SWidget>& Content,
	TSharedPtr<SBorder>* OutBand)
{
	const TSharedRef<SBorder> Band = SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
		.BorderBackgroundColor(FLinearColor::Transparent)
		.Padding(FMargin(Style.BandInset, 0.0f))
		[
			Content
		];
	if (OutBand)
	{
		*OutBand = Band;
	}
	return SNew(SBox).Padding(FMargin(-Style.BandInset, 0.0f, -Style.BandInset, 0.0f))[Band];
}

static TSharedRef<SWidget> BuildSpellsSection(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes, FAcUiHoverCardHotRows* OutHotRows)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (!Data.Spells.IsEmpty() || !Data.SpellcraftText.IsEmpty() || !Data.SpellsMoreNote.IsEmpty())
	{
		Box->AddSlot().AutoHeight()
		[
			BuildSectionHeader(Style, NSLOCTEXT("MattekarHoverCard", "SectionSpells", "Spells"), Data.SpellcraftText)
		];
	}
	for (const FAcUiHoverCardSpellRow& Spell : Data.Spells)
	{
		const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		if (Spell.Icon != nullptr)
		{
			const TSharedRef<SOverlay> IconLayers = SNew(SOverlay);
			if (Spell.IconRim != nullptr)
			{
				float Expand = 1.0f;
				Spell.IconRim->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Expand")), Expand);
				const float RimSide = Style.SmallIconSize * FMath::Max(1.0f, Expand);
				const TSharedPtr<FSlateBrush> RimBrush = MakeTextureBrush(OutBrushes, Spell.IconRim, RimSide);
				IconLayers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(RimSide).HeightOverride(RimSide)
					[
						SNew(SImage).Image(RimBrush.Get())
					]
				];
			}
			const TSharedPtr<FSlateBrush> IconBrush = MakeTextureBrush(OutBrushes, Spell.Icon, Style.SmallIconSize);
			IconLayers->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(Style.SmallIconSize).HeightOverride(Style.SmallIconSize)
				[
					SNew(SImage).Image(IconBrush.Get())
				]
			];
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 6.0f * Style.TextScale, 0.0f))
			[
				SNew(SBox).WidthOverride(Style.SmallIconSize).HeightOverride(Style.SmallIconSize)[IconLayers]
			];
		}
		Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)
		[
			MakeCardText(Style, Spell.Name, Style.BodyFont, Spell.bNameMuted ? Style.Muted : Style.Info)
		];
		if (!Spell.RightNote.IsEmpty())
		{
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f * Style.TextScale, 0.0f, 0.0f, 0.0f))
			[
				MakeCardText(Style, Spell.RightNote, Style.SmallNoteFont, Style.Muted)
			];
		}
		Box->AddSlot().AutoHeight()
		[
			MakeBandRow(Style, SNew(SBox).MinDesiredHeight(Style.RowHeight)[Row],
				OutHotRows ? &OutHotRows->Spells.AddDefaulted_GetRef() : nullptr)
		];
	}
	if (!Data.SpellsMoreNote.IsEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f * Style.TextScale, 0.0f, 0.0f))
		[
			MakeCardText(Style, Data.SpellsMoreNote, Style.SmallNoteFont, Style.Muted)
		];
	}
	if (Data.bHasMana)
	{
		const float TopGap = Data.Spells.IsEmpty() ? 0.0f : 6.0f * Style.TextScale;
		FAcUiHoverCardRow ManaRow;
		ManaRow.Label = NSLOCTEXT("MattekarHoverCard", "LabelMana", "Mana");
		ManaRow.Value = Data.ManaValueText;
		Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, TopGap, 0.0f, 0.0f))
		[
			BuildKeyValueRow(Style, ManaRow, OutBrushes)
		];
		const float Ratio = Data.MaxMana > 0
			? FMath::Clamp(static_cast<float>(Data.CurrentMana) / static_cast<float>(Data.MaxMana), 0.0f, 1.0f)
			: (Data.CurrentMana > 0 ? 1.0f : 0.0f);
		const float BarHeight = Style.ManaBarHeight;
		const TSharedPtr<FSlateBrush> TrackBrush = MakeSolidBrush(OutBrushes, Style.ManaTrack,
			FLinearColor::Transparent, 0.0f);
		const TSharedPtr<FSlateBrush> FillBrush = MakeSolidBrush(OutBrushes, Style.ManaFill,
			FLinearColor::Transparent, 0.0f);
		const TSharedRef<SOverlay> Bar = SNew(SOverlay);
		Bar->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SBorder).BorderImage(TrackBrush.Get()).Padding(0.0f)
		];
		if (Ratio > 0.0f)
		{
			Bar->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Fill)
			[
				SNew(SBox).WidthOverride(Style.InnerWidth * Ratio)
				[
					SNew(SBorder).BorderImage(FillBrush.Get()).Padding(0.0f)
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f * Style.TextScale, 0.0f, 3.0f * Style.TextScale))
		[
			SNew(SBox).HeightOverride(BarHeight)[Bar]
		];
		if (!Data.ManaCostLine.IsEmpty())
		{
			Box->AddSlot().AutoHeight()
			[
				MakeCardText(Style, Data.ManaCostLine, Style.SmallNoteFont, Style.Muted)
			];
		}
		if (!Data.ManaWarning.IsEmpty())
		{
			Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f * Style.TextScale, 0.0f, 0.0f))
			[
				MakeCardText(Style, Data.ManaWarning, Style.SmallNoteFont, Style.Warning)
			];
		}
	}
	if (!Data.CooldownLine.IsEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f * Style.TextScale, 0.0f, 0.0f))
		[
			MakeCardText(Style, Data.CooldownLine, Style.SmallNoteFont, Style.Muted)
		];
	}
	return Box;
}

static TSharedRef<SWidget> BuildBodyTextSection(const FCardStyle& Style, const FAcUiHoverCardData& Data)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	int32 RemainingLines = FMath::Max(1, Data.MaxBodyLines);
	TSharedPtr<FSlateFontMeasure> Measure;
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer() != nullptr)
	{
		Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	}
	for (int32 Index = 0; Index < Data.BodyNotes.Num() && RemainingLines > 0; ++Index)
	{
		const FAcUiHoverCardNote& Note = Data.BodyNotes[Index];
		if (Note.Text.IsEmpty())
		{
			continue;
		}
		const FText Shown = AcUiHoverCard::ShortenToLines(Note.Text, RemainingLines, Style.InnerWidth, Style.BodyFont);
		const int32 UsedLines = Measure.IsValid()
			? FMath::Max(1, CountWrappedLines(Shown.ToString(), Style.InnerWidth, Style.BodyFont, Measure.ToSharedRef()))
			: 1;
		RemainingLines = FMath::Max(0, RemainingLines - UsedLines);
		const TSharedRef<STextBlock> Block = MakeCardText(Style, Shown, Style.BodyFont,
			ColorForTone(Style, Note.Tone), false);
		Block->SetAutoWrapText(true);
		Block->SetWrapTextAt(Style.InnerWidth);
		Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, Index > 0 ? 4.0f * Style.TextScale : 0.0f, 0.0f, 0.0f))
		[
			Block
		];
	}
	return Box;
}

static TSharedRef<SWidget> BuildFootSection(const FCardStyle& Style, const FAcUiHoverCardData& Data)
{
	const float PairGap = 6.0f * Style.TextScale;
	const TSharedRef<SHorizontalBox> FootRow = SNew(SHorizontalBox);
	FootRow->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, PairGap, 0.0f))
	[
		MakeCardText(Style, NSLOCTEXT("MattekarHoverCard", "FootValue", "Value"), Style.BodyFont, Style.Muted)
	];
	FootRow->AddSlot().AutoWidth().VAlign(VAlign_Center)
	[
		MakeCardText(Style, Data.ValueText.IsEmpty() ? NSLOCTEXT("MattekarHoverCard", "UnknownFigure", "?") : Data.ValueText,
			Style.BodyBoldFont, Style.Text)
	];
	FootRow->AddSlot().FillWidth(1.0f)[SNew(SSpacer)];
	FootRow->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f * Style.TextScale, 0.0f, PairGap, 0.0f))
	[
		MakeCardText(Style, NSLOCTEXT("MattekarHoverCard", "FootBurden", "Burden"), Style.BodyFont, Style.Muted)
	];
	FootRow->AddSlot().AutoWidth().VAlign(VAlign_Center)
	[
		MakeCardText(Style, Data.BurdenText.IsEmpty() ? NSLOCTEXT("MattekarHoverCard", "UnknownFigure", "?") : Data.BurdenText,
			Style.BodyBoldFont, Style.Text)
	];
	return SNew(SBox).MinDesiredHeight(Style.RowHeight)[FootRow];
}

static TSharedRef<SWidget> BuildRowsSection(const FCardStyle& Style, const FText& HeaderTitle,
	TConstArrayView<FAcUiHoverCardRow> Rows, TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	if (!HeaderTitle.IsEmpty())
	{
		Box->AddSlot().AutoHeight()[BuildSectionHeader(Style, HeaderTitle)];
	}
	for (const FAcUiHoverCardRow& Row : Rows)
	{
		Box->AddSlot().AutoHeight()[BuildKeyValueRow(Style, Row, OutBrushes)];
	}
	return Box;
}

static TArray<FCardSection> BuildCardSections(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes, FAcUiHoverCardHotRows* OutHotRows)
{
	TArray<FCardSection> Sections;
	if (OutHotRows)
	{
		OutHotRows->Reset();
	}

	// 1. Head.
	Sections.Add({BuildHeadSection(Style, Data, OutBrushes), true, false});

	// Optional vendor/trade rows right below the head rule.
	if (!Data.TradeRows.IsEmpty())
	{
		Sections.Add({BuildRowsSection(Style, FText::GetEmpty(), Data.TradeRows, OutBrushes), false, false});
	}

	// 2. Main figures.
	if (!Data.FigureCells.IsEmpty() || !Data.MainFigures.IsEmpty())
	{
		Sections.Add({BuildMainFiguresSection(Style, Data, OutBrushes), false, false});
	}

	// 3. Protections.
	if (!Data.Protections.IsEmpty())
	{
		Sections.Add({BuildProtectionsSection(Style, Data, OutBrushes), false, false});
	}

	// 4. Ratings.
	if (!Data.Ratings.IsEmpty())
	{
		Sections.Add({BuildRatingsSection(Style, Data, OutBrushes), false, false});
	}

	// 5. Properties.
	if (!Data.Properties.IsEmpty())
	{
		Sections.Add({BuildRowsSection(Style, NSLOCTEXT("MattekarHoverCard", "SectionProperties", "Properties"),
			Data.Properties, OutBrushes), false, false});
	}

	// 6. Tags.
	if (!Data.Tags.IsEmpty())
	{
		Sections.Add({BuildTagsSection(Style, Data, OutBrushes), false, false});
	}

	// 7. Spells.
	if (!Data.Spells.IsEmpty() || !Data.SpellsMoreNote.IsEmpty() || Data.bHasMana || !Data.CooldownLine.IsEmpty())
	{
		Sections.Add({BuildSpellsSection(Style, Data, OutBrushes, OutHotRows), false, false});
	}

	// 8. Requires.
	if (!Data.Requires.IsEmpty())
	{
		Sections.Add({BuildRowsSection(Style, NSLOCTEXT("MattekarHoverCard", "SectionRequires", "Requires"),
			Data.Requires, OutBrushes), false, false});
	}

	// 9. Enchantments.
	if (!Data.EnchantmentsSummary.IsEmpty())
	{
		const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
		const FText ActiveText = Data.ActiveEnchantmentCount > 0
			? FText::Format(NSLOCTEXT("MattekarHoverCard", "EnchantmentsActive", "{0} active"),
				FText::AsNumber(Data.ActiveEnchantmentCount))
			: FText::GetEmpty();
		Box->AddSlot().AutoHeight()
		[
			BuildSectionHeader(Style, NSLOCTEXT("MattekarHoverCard", "SectionEnchantments", "Enchantments"), ActiveText)
		];
		Box->AddSlot().AutoHeight()
		[
			MakeBandRow(Style,
				SNew(SBox).MinDesiredHeight(Style.RowHeight).VAlign(VAlign_Center)
				[
					MakeCardText(Style, Data.EnchantmentsSummary, Style.BodyFont, ColorForTone(Style, Data.EnchantmentsTone))
				],
				OutHotRows ? &OutHotRows->Enchantments : nullptr)
		];
		if (!Data.EnchantmentsNote.IsEmpty())
		{
			Box->AddSlot().AutoHeight().Padding(FMargin(0.0f, 2.0f * Style.TextScale, 0.0f, 0.0f))
			[
				MakeCardText(Style, Data.EnchantmentsNote, Style.SmallNoteFont, Style.Muted)
			];
		}
		Sections.Add({Box, false, false});
	}

	// 10. Text.
	if (!Data.BodyNotes.IsEmpty())
	{
		Sections.Add({BuildBodyTextSection(Style, Data), false, false});
	}

	// 11. Foot.
	if (Data.bShowFoot)
	{
		Sections.Add({BuildFootSection(Style, Data), false, true});
	}

	return Sections;
}

static TSharedRef<SWidget> AssembleColumnStack(const FCardStyle& Style, TConstArrayView<FCardSection> Sections,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		if (Index > 0)
		{
			const bool bHeadRule = Sections[Index - 1].bIsHead && !Sections[Index].bIsFoot;
			Stack->AddSlot().AutoHeight()[BuildRule(Style, bHeadRule, OutBrushes)];
		}
		Stack->AddSlot().AutoHeight()[Sections[Index].Widget];
	}
	return Stack;
}

static TSharedRef<SWidget> AssembleMultiColumnCard(const FCardStyle& Style, const TArray<FCardSection>& Sections,
	int32 Columns, float ColumnInnerWidth, float ColumnGap, TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const float RuleHeight = 2.0f * Style.RuleGap + 1.0f;
	TArray<double> Heights;
	Heights.Reserve(Sections.Num());
	double MaxSection = 0.0;
	double TotalHeight = 0.0;
	for (const FCardSection& Section : Sections)
	{
		const TSharedRef<SBox> MeasureBox = SNew(SBox).WidthOverride(ColumnInnerWidth)[Section.Widget];
		MeasureBox->SlatePrepass(1.0f);
		const double H = MeasureBox->GetDesiredSize().Y;
		Heights.Add(H);
		MaxSection = FMath::Max(MaxSection, H);
		TotalHeight += H + RuleHeight;
	}
	// Optimal contiguous partition (binary search on the tallest column's height) so the last column
	// never absorbs leftover overflow from greedy packing.
	const auto PackIntoBuckets = [&](double Limit, TArray<TArray<FCardSection>>& OutBuckets) -> bool
	{
		OutBuckets.Reset();
		OutBuckets.AddDefaulted();
		double Cur = 0.0;
		for (int32 Index = 0; Index < Sections.Num(); ++Index)
		{
			const double Added = Heights[Index] + (OutBuckets.Last().IsEmpty() ? 0.0 : RuleHeight);
			if (!OutBuckets.Last().IsEmpty() && Cur + Added > Limit)
			{
				if (OutBuckets.Num() >= Columns)
				{
					return false;
				}
				OutBuckets.AddDefaulted();
				Cur = 0.0;
			}
			OutBuckets.Last().Add(Sections[Index]);
			Cur += Heights[Index] + (OutBuckets.Last().Num() > 1 ? RuleHeight : 0.0);
		}
		return true;
	};
	double Low = MaxSection;
	double High = TotalHeight;
	TArray<TArray<FCardSection>> Buckets;
	for (int32 Iter = 0; Iter < 24; ++Iter)
	{
		const double Mid = 0.5 * (Low + High);
		if (PackIntoBuckets(Mid, Buckets))
		{
			High = Mid;
		}
		else
		{
			Low = Mid;
		}
	}
	PackIntoBuckets(High + 0.5, Buckets);

	const TSharedPtr<FSlateBrush> DividerBrush = MakeSolidBrush(OutBrushes, Style.SectionRule,
		FLinearColor::Transparent, 0.0f);
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	bool bFirst = true;
	int32 ActiveCols = 0;
	for (const TArray<FCardSection>& ColSections : Buckets)
	{
		if (ColSections.IsEmpty())
		{
			continue;
		}
		if (!bFirst)
		{
			Row->AddSlot().AutoWidth().Padding(FMargin(ColumnGap * 0.5f, 0.0f))
			[
				SNew(SBox).WidthOverride(1.0f)
				[
					SNew(SBorder).BorderImage(DividerBrush.Get()).Padding(0.0f)
				]
			];
		}
		bFirst = false;
		++ActiveCols;
		Row->AddSlot().AutoWidth()
		[
			SNew(SBox).WidthOverride(ColumnInnerWidth)
			[
				AssembleColumnStack(Style, ColSections, OutBrushes)
			]
		];
	}

	const float PadY = Style.VerticalPadding;
	const float TotalWidth = 2.0f * Style.SideMargin + ActiveCols * ColumnInnerWidth +
		FMath::Max(0, ActiveCols - 1) * (ColumnGap + 1.0f);
	return SNew(SBox)
		.WidthOverride(TotalWidth)
		[
			SNew(SBox)
			.Padding(FMargin(Style.SideMargin, PadY, Style.SideMargin, PadY))
			[
				Row
			]
		];
}

/**
 * #8750: the Enchantments side window (standards/windows/hover_card.md "Behavior"): the title bold in the accent with
 * "<n> active" muted at its right, the head rule, then each enchantment's name in the spell colour and its effect line
 * muted under it, cut to two lines.
 */
static TSharedRef<SWidget> BuildEnchantmentsWindow(const FCardStyle& Style, const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes)
{
	const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
	const TSharedRef<SHorizontalBox> Head = SNew(SHorizontalBox);
	Head->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)
	[
		MakeCardText(Style, Data.Title, Style.TitleFont, Style.Accent)
	];
	if (Data.ActiveEnchantmentCount > 0)
	{
		Head->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.0f * Style.TextScale, 0.0f, 0.0f, 0.0f))
		[
			MakeCardText(Style, FText::Format(NSLOCTEXT("MattekarHoverCard", "EnchantmentsActive", "{0} active"),
				FText::AsNumber(Data.ActiveEnchantmentCount)), Style.SubtitleFont, Style.Muted)
		];
	}
	Stack->AddSlot().AutoHeight()[Head];
	Stack->AddSlot().AutoHeight()[BuildRule(Style, true, OutBrushes)];
	const float EntryGap = 4.0f * Style.TextScale;
	for (int32 Index = 0; Index < Data.Enchantments.Num(); ++Index)
	{
		const FAcUiHoverCardEnchantment& Entry = Data.Enchantments[Index];
		Stack->AddSlot().AutoHeight().Padding(FMargin(0.0f, Index > 0 ? EntryGap : 0.0f, 0.0f, 0.0f))
		[
			MakeCardText(Style, Entry.Name, Style.BodyFont, Style.Info)
		];
		if (!Entry.EffectLine.IsEmpty())
		{
			const TSharedRef<STextBlock> Line = MakeCardText(Style,
				AcUiHoverCard::ShortenToLines(Entry.EffectLine, 2, Style.InnerWidth, Style.SubtitleFont),
				Style.SubtitleFont, Style.Muted, false);
			Line->SetAutoWrapText(true);
			Line->SetWrapTextAt(Style.InnerWidth);
			Stack->AddSlot().AutoHeight()[Line];
		}
	}
	return SNew(SBox)
		.WidthOverride(Style.CardWidth)
		[
			SNew(SBox)
			.Padding(FMargin(Style.SideMargin, Style.VerticalPadding, Style.SideMargin, Style.VerticalPadding))
			[
				Stack
			]
		];
}

TSharedRef<SWidget> AcUiHoverCard::BuildWidget(const FAcUiHoverCardData& Data,
	TArray<TSharedPtr<FSlateBrush>>& OutBrushes, FAcUiHoverCardHotRows* OutHotRows)
{
	const FCardStyle Style = ResolveCardStyle();
	const float PadY = Style.VerticalPadding;
	if (Data.bEnchantmentsWindow)
	{
		if (OutHotRows)
		{
			OutHotRows->Reset();
		}
		return BuildEnchantmentsWindow(Style, Data, OutBrushes);
	}

	TArray<FCardSection> SingleSections = BuildCardSections(Style, Data, OutBrushes, OutHotRows);
	TSharedRef<SWidget> SingleCard = SNew(SBox)
		.WidthOverride(Style.CardWidth)
		[
			SNew(SBox)
			.Padding(FMargin(Style.SideMargin, PadY, Style.SideMargin, PadY))
			[
				AssembleColumnStack(Style, SingleSections, OutBrushes)
			]
		];

	// Ordinary cards fit in one column at the theme's exact width. Only when a very tall card
	// (e.g., worst-case item at Text Scale 1.5) would clip off the viewport do we flow whole
	// sections into side-by-side columns.
	if (Data.AvailableRoom.X <= 0.0 || Data.AvailableRoom.Y <= 0.0 || SingleSections.Num() <= 2 ||
		!FSlateApplication::IsInitialized() || FSlateApplication::Get().GetRenderer() == nullptr)
	{
		return SingleCard;
	}
	SingleCard->SlatePrepass(1.0f);
	if (SingleCard->GetDesiredSize().Y <= Data.AvailableRoom.Y)
	{
		return SingleCard;
	}

	const float ColumnGap = Style.ColumnGap;
	TSharedRef<SWidget> BestCard = SingleCard;
	double BestHeight = SingleCard->GetDesiredSize().Y;
	for (int32 Columns = 2; Columns <= 4; ++Columns)
	{
		const float MaxPerCol = (static_cast<float>(Data.AvailableRoom.X) - 2.0f * Style.SideMargin -
			(Columns - 1) * (ColumnGap + 1.0f)) / static_cast<float>(Columns);
		if (MaxPerCol < 180.0f)
		{
			break;
		}
		FCardStyle ColStyle = Style;
		ColStyle.InnerWidth = FMath::Min(Style.InnerWidth, MaxPerCol);
		TArray<TSharedPtr<FSlateBrush>> CandidateBrushes;
		FAcUiHoverCardHotRows CandidateHotRows;
		TArray<FCardSection> ColSections = BuildCardSections(ColStyle, Data, CandidateBrushes, &CandidateHotRows);
		TSharedRef<SWidget> Candidate = AssembleMultiColumnCard(ColStyle, ColSections, Columns,
			ColStyle.InnerWidth, ColumnGap, CandidateBrushes);
		Candidate->SlatePrepass(1.0f);
		const FVector2D Size = Candidate->GetDesiredSize();
		if (Size.Y < BestHeight)
		{
			BestHeight = Size.Y;
			BestCard = Candidate;
			OutBrushes = MoveTemp(CandidateBrushes);
			if (OutHotRows)
			{
				*OutHotRows = MoveTemp(CandidateHotRows);
			}
		}
		if (Size.X <= Data.AvailableRoom.X && Size.Y <= Data.AvailableRoom.Y)
		{
			return BestCard;
		}
	}
	return BestCard;
}
