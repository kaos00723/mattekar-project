#include "Kit/AcUiHoverCard.h"

#include "AcUiPresentation.h"
#include "AcUiTheme.h"

#include "Widgets/Layout/SBorder.h"

// #8750: what a Shift-held item card reads and bands (its hot rows and side window), and the card's words for tooling,
// apart from the card's Slate layout in AcUiHoverCard.cpp.

TSharedPtr<SBorder> AcUiHoverCard::FindHotRow(const FAcUiHoverCardHotRows& Rows, const FAcUiHoverCardHot& Hot)
{
	switch (Hot.Kind)
	{
	case EAcUiHoverCardHotKind::Spell:
		return Rows.Spells.IsValidIndex(Hot.Index) ? Rows.Spells[Hot.Index] : nullptr;
	case EAcUiHoverCardHotKind::Enchantments:
		return Rows.Enchantments;
	case EAcUiHoverCardHotKind::None:
	default:
		return nullptr;
	}
}

FAcUiHoverCardHot AcUiHoverCard::FindHotAt(const FAcUiHoverCardHotRows& Rows, const FVector2D& AbsolutePoint)
{
	const auto IsUnder = [&AbsolutePoint](const TSharedPtr<SBorder>& Row)
	{
		if (!Row.IsValid())
		{
			return false;
		}
		const FGeometry& Geometry = Row->GetTickSpaceGeometry();
		return Geometry.GetLocalSize().X > 0.0 && Geometry.IsUnderLocation(AbsolutePoint);
	};
	for (int32 Index = 0; Index < Rows.Spells.Num(); ++Index)
	{
		if (IsUnder(Rows.Spells[Index]))
		{
			return {EAcUiHoverCardHotKind::Spell, Index};
		}
	}
	if (IsUnder(Rows.Enchantments))
	{
		return {EAcUiHoverCardHotKind::Enchantments, INDEX_NONE};
	}
	return FAcUiHoverCardHot();
}

void AcUiHoverCard::ShowHotBand(const FAcUiHoverCardHotRows& Rows, const FAcUiHoverCardHot& Hot)
{
	const FLinearColor Band = AcUiTheme::Get().Get(FName(TEXT("hoverCard.hotBand")), AcUiPresentation::IsHighContrast());
	const TSharedPtr<SBorder> HotRow = FindHotRow(Rows, Hot);
	const auto Paint = [&Band, &HotRow](const TSharedPtr<SBorder>& Row)
	{
		if (Row.IsValid())
		{
			Row->SetBorderBackgroundColor(Row == HotRow ? FSlateColor(Band) : FSlateColor(FLinearColor::Transparent));
		}
	};
	for (const TSharedPtr<SBorder>& Row : Rows.Spells)
	{
		Paint(Row);
	}
	Paint(Rows.Enchantments);
}

TSharedPtr<const FAcUiHoverCardData> AcUiHoverCard::MakeSideCard(const FAcUiHoverCardData& ItemCard,
	const FAcUiHoverCardHot& Hot)
{
	if (Hot.Kind == EAcUiHoverCardHotKind::Spell)
	{
		return ItemCard.Spells.IsValidIndex(Hot.Index) ? ItemCard.Spells[Hot.Index].SpellCard : nullptr;
	}
	if (Hot.Kind == EAcUiHoverCardHotKind::Enchantments && !ItemCard.Enchantments.IsEmpty())
	{
		const TSharedRef<FAcUiHoverCardData> Window = MakeShared<FAcUiHoverCardData>();
		Window->bEnchantmentsWindow = true;
		Window->Title = NSLOCTEXT("MattekarHoverCard", "SectionEnchantments", "Enchantments");
		Window->ActiveEnchantmentCount = FMath::Max(ItemCard.ActiveEnchantmentCount, ItemCard.Enchantments.Num());
		Window->Enchantments = ItemCard.Enchantments;
		return Window;
	}
	return nullptr;
}

FText AcUiHoverCard::ToText(const FAcUiHoverCardData& Data)
{
	TArray<FString> Parts;
	// The card keeps a subtitle piece's words together with no-break spaces; its text reads them as spaces.
	const auto AddLine = [&Parts](const FText& Text)
	{
		if (!Text.IsEmpty())
		{
			Parts.Add(Text.ToString().Replace(TEXT("\u00A0"), TEXT(" ")));
		}
	};
	const auto AddRow = [&Parts](const FAcUiHoverCardRow& Row)
	{
		if (Row.Label.IsEmpty() && Row.Value.IsEmpty())
		{
			return;
		}
		if (Row.bStandalone || Row.Value.IsEmpty())
		{
			Parts.Add(Row.Label.ToString());
		}
		else if (Row.Label.IsEmpty())
		{
			Parts.Add(Row.Value.ToString());
		}
		else
		{
			Parts.Add(Row.SubValue.IsEmpty()
				? FString::Printf(TEXT("%s: %s"), *Row.Label.ToString(), *Row.Value.ToString())
				: FString::Printf(TEXT("%s: %s, %s"), *Row.Label.ToString(), *Row.Value.ToString(),
					*Row.SubValue.ToString()));
		}
	};

	if (Data.bEnchantmentsWindow)
	{
		Parts.Add(FString::Printf(TEXT("%s (%d active)"), *Data.Title.ToString(), Data.ActiveEnchantmentCount));
		for (const FAcUiHoverCardEnchantment& Entry : Data.Enchantments)
		{
			AddLine(Entry.Name);
			AddLine(Entry.EffectLine);
		}
		return FText::FromString(FString::Join(Parts, TEXT("\n")));
	}
	AddLine(Data.Title);
	AddLine(Data.Subtitle);
	for (const FAcUiHoverCardRow& Row : Data.TradeRows)
	{
		AddRow(Row);
	}
	if (!Data.FigureCells.IsEmpty())
	{
		AddLine(Data.FigureCellsTitle);
		for (const FAcUiHoverCardCell& Cell : Data.FigureCells)
		{
			Parts.Add(FString::Printf(TEXT("%s: %s"), *Cell.Label.ToString(), *Cell.Value.ToString()));
		}
	}
	for (const FAcUiHoverCardRow& Row : Data.MainFigures)
	{
		AddRow(Row);
	}
	for (const FAcUiHoverCardProtection& Prot : Data.Protections)
	{
		Parts.Add(FString::Printf(TEXT("%s: %s (%s)"), *Prot.DamageName.ToString(), *Prot.RatingWord.ToString(),
			*Prot.ValueText.ToString()));
	}
	if (!Data.Ratings.IsEmpty())
	{
		Parts.Add(TEXT("Ratings"));
		for (const FAcUiHoverCardCell& Cell : Data.Ratings)
		{
			Parts.Add(FString::Printf(TEXT("%s: %s"), *Cell.Label.ToString(), *Cell.Value.ToString()));
		}
	}
	if (!Data.Properties.IsEmpty())
	{
		Parts.Add(TEXT("Properties"));
		for (const FAcUiHoverCardRow& Row : Data.Properties)
		{
			AddRow(Row);
		}
	}
	if (!Data.Tags.IsEmpty())
	{
		TArray<FString> TagStrings;
		for (const FText& Tag : Data.Tags)
		{
			TagStrings.Add(Tag.ToString());
		}
		Parts.Add(FString::Join(TagStrings, TEXT(", ")));
	}
	if (!Data.Spells.IsEmpty() || !Data.SpellsMoreNote.IsEmpty() || Data.bHasMana)
	{
		Parts.Add(Data.SpellcraftText.IsEmpty() ? TEXT("Spells")
			: FString::Printf(TEXT("Spells (%s)"), *Data.SpellcraftText.ToString()));
		for (const FAcUiHoverCardSpellRow& Spell : Data.Spells)
		{
			Parts.Add(Spell.RightNote.IsEmpty() ? Spell.Name.ToString()
				: FString::Printf(TEXT("%s (%s)"), *Spell.Name.ToString(), *Spell.RightNote.ToString()));
		}
		AddLine(Data.SpellsMoreNote);
		if (Data.bHasMana)
		{
			Parts.Add(FString::Printf(TEXT("Mana: %s"), *Data.ManaValueText.ToString()));
		}
		AddLine(Data.ManaCostLine);
		AddLine(Data.ManaWarning);
		AddLine(Data.CooldownLine);
	}
	if (!Data.Requires.IsEmpty())
	{
		Parts.Add(TEXT("Requires"));
		for (const FAcUiHoverCardRow& Row : Data.Requires)
		{
			AddRow(Row);
		}
	}
	if (!Data.EnchantmentsSummary.IsEmpty())
	{
		Parts.Add(Data.ActiveEnchantmentCount > 0
			? FString::Printf(TEXT("Enchantments (%d active)"), Data.ActiveEnchantmentCount) : TEXT("Enchantments"));
		AddLine(Data.EnchantmentsSummary);
		AddLine(Data.EnchantmentsNote);
	}
	for (const FAcUiHoverCardNote& Note : Data.BodyNotes)
	{
		AddLine(Note.Text);
	}
	if (Data.bShowFoot)
	{
		Parts.Add(FString::Printf(TEXT("Value: %s"),
			Data.ValueText.IsEmpty() ? TEXT("?") : *Data.ValueText.ToString()));
		Parts.Add(FString::Printf(TEXT("Burden: %s"),
			Data.BurdenText.IsEmpty() ? TEXT("?") : *Data.BurdenText.ToString()));
	}
	return FText::FromString(FString::Join(Parts, TEXT("\n")));
}
