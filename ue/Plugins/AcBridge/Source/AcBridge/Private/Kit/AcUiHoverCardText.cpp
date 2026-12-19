#include "Kit/AcUiHoverCardText.h"

#include "Kit/AcUiHoverCard.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

// How the hover card fits text to its width before it is laid out: counting wrapped lines, shortening to a
// line budget, and breaking a dot-separated line between its pieces.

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

int32 AcUiHoverCardText::CountWrappedLines(const FString& Text, float MaxWidth, const FSlateFontInfo& Font,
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
	if (AcUiHoverCardText::CountWrappedLines(Source, MaxWidth, Font, Measure) <= MaxLines)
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
		// A cut right after a dot separator drops the dot too, so "..." never follows one.
		if (Prefix.EndsWith(TEXT("\u00B7")))
		{
			Prefix.LeftChopInline(1);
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
		if (AcUiHoverCardText::CountWrappedLines(Candidate, MaxWidth, Font, Measure) <= MaxLines)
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
			if (AcUiHoverCardText::CountWrappedLines(Source.Left(Mid) + TEXT("..."), MaxWidth, Font, Measure) <= MaxLines)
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

FText AcUiHoverCard::BreakAtSeparators(const FText& Text, float MaxWidth, const FSlateFontInfo& Font)
{
	static const FString Separator = TEXT("  \u00B7  ");
	const FString Source = Text.ToString();
	if (MaxWidth <= 1.0f || !Source.Contains(Separator) ||
		!FSlateApplication::IsInitialized() || FSlateApplication::Get().GetRenderer() == nullptr)
	{
		return Text;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	TArray<FString> Pieces;
	Source.ParseIntoArray(Pieces, *Separator, true);
	TArray<FString> Lines;
	FString Line;
	for (const FString& Piece : Pieces)
	{
		if (Line.IsEmpty())
		{
			Line = Piece;
			continue;
		}
		const FString Joined = Line + Separator + Piece;
		// A pixel of slack keeps the block's own wrap from breaking a line this pass judged to fit.
		if (Measure->Measure(Joined, Font).X <= MaxWidth - 1.0f)
		{
			Line = Joined;
		}
		else
		{
			Lines.Add(MoveTemp(Line));
			Line = Piece;
		}
	}
	Lines.Add(MoveTemp(Line));
	return FText::AsCultureInvariant(FString::Join(Lines, TEXT("\n")));
}
