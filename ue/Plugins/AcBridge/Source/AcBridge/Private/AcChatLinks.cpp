#include "AcChatLinks.h"

#include "Math/UnrealMathUtility.h"
#include "Misc/CString.h"

static constexpr TCHAR GAcChatLinkOpen[] = TEXT("<Tell:IIDString:");
static constexpr TCHAR GAcChatLinkClose[] = TEXT("<\\Tell>");
static constexpr TCHAR GAcChatLinkEscapedClose[] = TEXT("<\\\\Tell>");
static constexpr int32 GAcChatLinkOpenLength = UE_ARRAY_COUNT(GAcChatLinkOpen) - 1;
// Dereth's exterior map coordinates span [-101.95, 102.85] (AcMapCoordinates.h); cap at 103 to reject unrelated numbers.
static constexpr double GAcMaxCoordinateMagnitude = 103.0;

struct FAcChatLinkSpan
{
	uint32 Id = 0;
	int32 PayloadStart = 0;
	int32 HeaderEnd = 0;
	int32 LabelEnd = 0;
	int32 Next = 0;
};

// The tag's id: a uint32 in decimal, or in hex after 0x (retail writes 0x%08X; plugins write either).
static bool ParseLinkId(const FString& Token, uint32& OutId)
{
	const bool bHex = Token.StartsWith(TEXT("0x"), ESearchCase::IgnoreCase);
	const FString Digits = bHex ? Token.Mid(2) : Token;
	if (Digits.IsEmpty() || Digits.Len() > (bHex ? 8 : 10))
	{
		return false;
	}
	uint64 Value = 0;
	for (const TCHAR Character : Digits)
	{
		const int32 Digit = FChar::IsDigit(Character) ? Character - TEXT('0')
			: bHex && FChar::IsHexDigit(Character) ? FChar::ToUpper(Character) - TEXT('A') + 10 : -1;
		if (Digit < 0)
		{
			return false;
		}
		Value = Value * (bHex ? 16u : 10u) + static_cast<uint64>(Digit);
	}
	if (Value > MAX_uint32)
	{
		return false;
	}
	OutId = static_cast<uint32>(Value);
	return true;
}

static int32 FindLinkClose(const FString& Raw, int32 SearchStart, int32& OutNext)
{
	const int32 OrdinaryClose = Raw.Find(GAcChatLinkClose, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchStart);
	const int32 EscapedClose = Raw.Find(GAcChatLinkEscapedClose, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchStart);
	// Some Decal plugins double the close tag's backslash. Use the first terminator.
	const bool bEscapedCloseFirst = EscapedClose != INDEX_NONE && (OrdinaryClose == INDEX_NONE || EscapedClose < OrdinaryClose);
	const int32 Close = bEscapedCloseFirst ? EscapedClose : OrdinaryClose;
	OutNext = Close == INDEX_NONE ? INDEX_NONE : Close +
		(bEscapedCloseFirst ? UE_ARRAY_COUNT(GAcChatLinkEscapedClose) : UE_ARRAY_COUNT(GAcChatLinkClose)) - 1;
	return Close;
}

static bool TryParsePlainLink(const FString& Raw, int32 IdStart, FAcChatLinkSpan& Out)
{
	const int32 HeaderEnd = Raw.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, IdStart);
	const int32 Colon = Raw.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, IdStart);
	uint32 Id = 0;
	if (Colon == INDEX_NONE || Colon + 1 >= HeaderEnd || !ParseLinkId(Raw.Mid(IdStart, Colon - IdStart), Id))
	{
		return false;
	}
	int32 Next = INDEX_NONE;
	const int32 LabelEnd = FindLinkClose(Raw, HeaderEnd + 1, Next);
	const int32 Nested = Raw.Find(TEXT("<Tell:"), ESearchCase::CaseSensitive, ESearchDir::FromStart, HeaderEnd + 1);
	// A tag inside the label makes the outer link malformed.
	if (LabelEnd <= HeaderEnd + 1 || (Nested != INDEX_NONE && Nested <= LabelEnd))
	{
		return false;
	}
	Out = {Id, Colon + 1, HeaderEnd, LabelEnd, Next};
	return true;
}

static bool TryParseRepeatedLink(const FString& Raw, int32 IdStart, FAcChatLinkSpan& Out)
{
	const int32 Colon = Raw.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, IdStart);
	const int32 InnerStart = Colon + 1;
	uint32 OuterId = 0;
	if (Colon == INDEX_NONE ||
		!Raw.Mid(InnerStart, GAcChatLinkOpenLength).Equals(GAcChatLinkOpen, ESearchCase::CaseSensitive) ||
		!ParseLinkId(Raw.Mid(IdStart, Colon - IdStart), OuterId))
	{
		return false;
	}
	FAcChatLinkSpan Inner;
	if (!TryParsePlainLink(Raw, InnerStart + GAcChatLinkOpenLength, Inner) || Inner.Id != OuterId ||
		!Raw.IsValidIndex(Inner.Next) || Raw[Inner.Next] != TEXT('>'))
	{
		return false;
	}
	// The same complete inner link appears in both fields of the outer loot-coordinate link.
	const int32 InnerLength = Inner.Next - InnerStart;
	const int32 LabelStart = Inner.Next + 1;
	const int32 ExpectedClose = LabelStart + InnerLength;
	int32 Next = INDEX_NONE;
	if (ExpectedClose >= Raw.Len() ||
		!Raw.Mid(LabelStart, InnerLength).Equals(Raw.Mid(InnerStart, InnerLength), ESearchCase::CaseSensitive) ||
		FindLinkClose(Raw, ExpectedClose, Next) != ExpectedClose)
	{
		return false;
	}
	Out = Inner;
	Out.Next = Next;
	return true;
}

bool AcChatLinks::Parse(const FString& Raw, FString& OutShown, TArray<FAcChatLink>& OutLinks)
{
	OutShown.Reset();
	OutLinks.Reset();
	int32 Cursor = 0;
	while (Cursor < Raw.Len())
	{
		const int32 Open = Raw.Find(GAcChatLinkOpen, ESearchCase::CaseSensitive, ESearchDir::FromStart, Cursor);
		if (Open == INDEX_NONE)
		{
			break;
		}
		const int32 IdStart = Open + GAcChatLinkOpenLength;
		FAcChatLinkSpan Span;
		if (!TryParseRepeatedLink(Raw, IdStart, Span) && !TryParsePlainLink(Raw, IdStart, Span))
		{
			// Not a link: shown as written, up to the next possible tag.
			OutShown += Raw.Mid(Cursor, IdStart - Cursor);
			Cursor = IdStart;
			continue;
		}
		OutShown += Raw.Mid(Cursor, Open - Cursor);
		FAcChatLink& Link = OutLinks.AddDefaulted_GetRef();
		Link.Id = Span.Id;
		Link.Text = Raw.Mid(Span.PayloadStart, Span.HeaderEnd - Span.PayloadStart);
		Link.Start = OutShown.Len();
		const FString Label = Raw.Mid(Span.HeaderEnd + 1, Span.LabelEnd - Span.HeaderEnd - 1);
		Link.Length = Label.Len();
		OutShown += Label;
		Cursor = Span.Next;
	}
	if (OutLinks.IsEmpty())
	{
		OutShown.Reset();
		return false;
	}
	OutShown += Raw.Mid(Cursor);
	return true;
}

static bool IsAsciiDigit(TCHAR Character)
{
	return Character >= TEXT('0') && Character <= TEXT('9');
}

static bool IsHorizontalSpace(TCHAR Character)
{
	return Character == TEXT(' ') || Character == TEXT('\t');
}

static bool ParseCoordinateMagnitude(const FString& Text, int32 Start, int32& OutEnd, double& OutValue)
{
	const int32 Length = Text.Len();
	int32 Cursor = Start;
	int32 IntegerDigits = 0;
	while (Cursor < Length && IsAsciiDigit(Text[Cursor]))
	{
		++IntegerDigits;
		++Cursor;
	}
	if (IntegerDigits < 1 || IntegerDigits > 3)
	{
		return false;
	}
	if (Cursor < Length && Text[Cursor] == TEXT('.'))
	{
		++Cursor;
		int32 FractionalDigits = 0;
		while (Cursor < Length && IsAsciiDigit(Text[Cursor]))
		{
			++FractionalDigits;
			++Cursor;
		}
		if (FractionalDigits < 1)
		{
			return false;
		}
	}
	if (Cursor < Length && Text[Cursor] == TEXT('.'))
	{
		return false;
	}
	const double Value = FCString::Atod(*Text.Mid(Start, Cursor - Start));
	if (!FMath::IsFinite(Value) || Value < 0.0 || Value > GAcMaxCoordinateMagnitude)
	{
		return false;
	}
	OutEnd = Cursor;
	OutValue = Value;
	return true;
}

static bool TryParseCoordinateAt(const FString& Text, int32 Start, FAcChatLink& OutLink)
{
	const int32 Length = Text.Len();
	if (Start < 0 || Start >= Length || !IsAsciiDigit(Text[Start]))
	{
		return false;
	}
	if (Start > 0)
	{
		const TCHAR Previous = Text[Start - 1];
		if (FChar::IsAlnum(Previous) || Previous == TEXT('_') || Previous == TEXT('.')
			|| Previous == TEXT('-') || Previous == TEXT('+'))
		{
			return false;
		}
	}
	int32 Cursor = Start;
	double NsMagnitude = 0.0;
	if (!ParseCoordinateMagnitude(Text, Cursor, Cursor, NsMagnitude))
	{
		return false;
	}
	if (Cursor < Length && Text[Cursor] == TEXT(' '))
	{
		++Cursor;
	}
	if (Cursor >= Length)
	{
		return false;
	}
	const TCHAR NsChar = Text[Cursor];
	const bool bNorth = NsChar == TEXT('N') || NsChar == TEXT('n');
	const bool bSouth = NsChar == TEXT('S') || NsChar == TEXT('s');
	if (!bNorth && !bSouth)
	{
		return false;
	}
	++Cursor;

	const int32 SpaceStart = Cursor;
	while (Cursor < Length && IsHorizontalSpace(Text[Cursor]))
	{
		++Cursor;
	}
	if (Cursor < Length && Text[Cursor] == TEXT(','))
	{
		++Cursor;
		while (Cursor < Length && IsHorizontalSpace(Text[Cursor]))
		{
			++Cursor;
		}
	}
	else if (Cursor == SpaceStart)
	{
		return false;
	}

	double EwMagnitude = 0.0;
	if (!ParseCoordinateMagnitude(Text, Cursor, Cursor, EwMagnitude))
	{
		return false;
	}
	if (Cursor < Length && Text[Cursor] == TEXT(' '))
	{
		++Cursor;
	}
	if (Cursor >= Length)
	{
		return false;
	}
	const TCHAR EwChar = Text[Cursor];
	const bool bEast = EwChar == TEXT('E') || EwChar == TEXT('e');
	const bool bWest = EwChar == TEXT('W') || EwChar == TEXT('w');
	if (!bEast && !bWest)
	{
		return false;
	}
	++Cursor;

	if (Cursor < Length)
	{
		const TCHAR Next = Text[Cursor];
		if (FChar::IsAlnum(Next) || Next == TEXT('_') || Next == TEXT('+') || Next == TEXT('-')
			|| (Next == TEXT('.') && Cursor + 1 < Length && FChar::IsAlnum(Text[Cursor + 1])))
		{
			return false;
		}
	}

	OutLink = {};
	OutLink.Kind = EAcChatLinkKind::Coordinate;
	OutLink.Start = Start;
	OutLink.Length = Cursor - Start;
	OutLink.NorthSouth = bSouth && NsMagnitude != 0.0 ? -NsMagnitude : NsMagnitude;
	OutLink.EastWest = bWest && EwMagnitude != 0.0 ? -EwMagnitude : EwMagnitude;
	return true;
}

bool AcChatLinks::FindCoordinates(const FString& Text, TArray<FAcChatLink>& OutLinks)
{
	OutLinks.Reset();
	const int32 Length = Text.Len();
	for (int32 Cursor = 0; Cursor < Length;)
	{
		FAcChatLink Link;
		if (TryParseCoordinateAt(Text, Cursor, Link))
		{
			Cursor = Link.Start + Link.Length;
			OutLinks.Add(MoveTemp(Link));
		}
		else
		{
			++Cursor;
		}
	}
	return !OutLinks.IsEmpty();
}

void AcChatLinks::AppendCoordinates(const FString& Shown, TArray<FAcChatLink>& InOutLinks, int32 ExcludedStart,
	int32 ExcludedLength)
{
	TArray<FAcChatLink> Found;
	if (!FindCoordinates(Shown, Found))
	{
		return;
	}
	const int32 ExcludedEnd = ExcludedLength > 0 ? ExcludedStart + ExcludedLength : ExcludedStart;
	const auto Overlaps = [](int32 AStart, int32 AEnd, int32 BStart, int32 BEnd)
	{
		return AStart < BEnd && BStart < AEnd;
	};
	bool bAdded = false;
	for (FAcChatLink& Candidate : Found)
	{
		const int32 CandidateEnd = Candidate.Start + Candidate.Length;
		if (ExcludedLength > 0 && Overlaps(Candidate.Start, CandidateEnd, ExcludedStart, ExcludedEnd))
		{
			continue;
		}
		const bool bOverlapsExisting = InOutLinks.ContainsByPredicate(
			[&Candidate, CandidateEnd, &Overlaps](const FAcChatLink& Existing)
			{
				return Overlaps(Candidate.Start, CandidateEnd, Existing.Start, Existing.Start + Existing.Length);
			});
		if (!bOverlapsExisting)
		{
			InOutLinks.Add(MoveTemp(Candidate));
			bAdded = true;
		}
	}
	if (bAdded && InOutLinks.Num() > 1)
	{
		InOutLinks.Sort([](const FAcChatLink& Left, const FAcChatLink& Right)
		{
			return Left.Start < Right.Start;
		});
	}
}
