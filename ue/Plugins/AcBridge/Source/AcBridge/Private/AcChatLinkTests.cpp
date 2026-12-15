#include "AcChatLinks.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcChatLineText.h"
#include "AcChatTestFixture.h"
#include "AcUiCommandPointer.h"

#include "Misc/App.h"
#include "Misc/AutomationTest.h"

#include <cmath>

// #5489: retail's <Tell:IIDString:id:text>label<\Tell> links in a plugin's chat line. The log shows the label,
// underlined; a click on it hands the id and text to the plugins, as the retail client's link click does.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChatLinksParseTest,
	"Mattekar.UI.Chat.Links.Parse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChatLinksParseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString Shown;
	TArray<FAcChatLink> Links;
	const bool bVTank = AcChatLinks::Parse(
		TEXT("[VTank] WARNING: No loot profile set. To use Alinco, <Tell:IIDString:0:vt3:setalinco>click here<\\Tell>."),
		Shown, Links);
	TestTrue(TEXT("a plugin's link is found"), bVTank && Links.Num() == 1);
	TestEqual(TEXT("the line shows the label"), Shown,
		FString(TEXT("[VTank] WARNING: No loot profile set. To use Alinco, click here.")));
	if (Links.Num() == 1)
	{
		TestEqual(TEXT("the label's span"), Shown.Mid(Links[0].Start, Links[0].Length), FString(TEXT("click here")));
		TestEqual(TEXT("its id"), Links[0].Id, 0u);
		TestEqual(TEXT("its text keeps every colon after the id"), Links[0].Text, FString(TEXT("vt3:setalinco")));
	}

	TestTrue(TEXT("two links on a line"), AcChatLinks::Parse(
		TEXT("<Tell:IIDString:2017943899:GoArrow_ChatCommand>Update Now<\\Tell> | <Tell:IIDString:0x0000000A:No>Later<\\Tell>"),
		Shown, Links) && Links.Num() == 2);
	if (Links.Num() == 2)
	{
		TestEqual(TEXT("shown"), Shown, FString(TEXT("Update Now | Later")));
		TestEqual(TEXT("a decimal id"), Links[0].Id, 2017943899u);
		TestEqual(TEXT("a 0x id, as retail writes it"), Links[1].Id, 10u);
		TestEqual(TEXT("the second label's span"), Shown.Mid(Links[1].Start, Links[1].Length), FString(TEXT("Later")));
	}

	TestTrue(TEXT("both close forms can appear together"), AcChatLinks::Parse(
		TEXT("<Tell:IIDString:9:-7>(Rare)<\\\\Tell> Pearl | <Tell:IIDString:8:details>Details<\\Tell>"),
		Shown, Links) && Links.Num() == 2 && Shown == TEXT("(Rare) Pearl | Details") && Links[0].Id == 9u &&
		Links[0].Text == TEXT("-7") && Shown.Mid(Links[0].Start, Links[0].Length) == TEXT("(Rare)") &&
		Shown.Mid(Links[1].Start, Links[1].Length) == TEXT("Details"));

	const FString Coordinate(TEXT("12.34N, 56.78E"));
	const FString Inner = FString::Printf(TEXT("<Tell:IIDString:110011:%s>%s<\\Tell>"), *Coordinate, *Coordinate);
	const FString Wrapped = FString::Printf(TEXT("<Tell:IIDString:9:-7>(Trophy)<\\\\Tell> Example (<Tell:IIDString:110011:%s>%s<\\Tell>)"),
		*Inner, *Inner);
	TestTrue(TEXT("a repeated coordinate tag becomes one link beside the item link"), AcChatLinks::Parse(Wrapped, Shown, Links) &&
		Links.Num() == 2 && Shown == TEXT("(Trophy) Example (12.34N, 56.78E)") && Links[0].Id == 9u &&
		Links[1].Id == 110011u && Links[1].Text == Coordinate && Shown.Mid(Links[1].Start, Links[1].Length) == Coordinate);

	TestFalse(TEXT("a line with no link"), AcChatLinks::Parse(TEXT("Hello there."), Shown, Links));
	TestTrue(TEXT("leaves nothing"), Shown.IsEmpty() && Links.IsEmpty());
	TestFalse(TEXT("an unclosed link is not one"), AcChatLinks::Parse(TEXT("<Tell:IIDString:1:x>open"), Shown, Links));
	TestFalse(TEXT("nor an id that is not a number"), AcChatLinks::Parse(TEXT("<Tell:IIDString:z:x>a<\\Tell>"), Shown, Links));
	TestFalse(TEXT("nor one past 32 bits"), AcChatLinks::Parse(TEXT("<Tell:IIDString:4294967296:x>a<\\Tell>"), Shown, Links));
	TestFalse(TEXT("nor one with no label"), AcChatLinks::Parse(TEXT("<Tell:IIDString:1:x><\\Tell>"), Shown, Links));
	TestTrue(TEXT("a link nested in another: the outer markup stays as written, the inner one is a link"), AcChatLinks::Parse(
		TEXT("<Tell:IIDString:1:a>x <Tell:IIDString:2:b>y<\\Tell> z<\\Tell>"), Shown, Links) && Links.Num() == 1 &&
		Shown == TEXT("<Tell:IIDString:1:a>x y z<\\Tell>") && Links[0].Id == 2u &&
		Shown.Mid(Links[0].Start, Links[0].Length) == TEXT("y"));
	TestTrue(TEXT("markup that is not a link stays as written beside one"), AcChatLinks::Parse(
		TEXT("<Tell:IIDString:bad>x <Tell:IIDString:7:go>Go<\\Tell>"), Shown, Links) && Links.Num() == 1 &&
		Shown == TEXT("<Tell:IIDString:bad>x Go") && Links[0].Id == 7u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChatLinksLogTest,
	"Mattekar.UI.Chat.Links.Log",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChatLinksLogTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FAcChatLog Log;
	FAcUiSystemMessage Plugin;
	Plugin.Text = TEXT("<{ GoArrow }> Update? <Tell:IIDString:2017943899:GoArrow_ChatCommand>Update Now<\\Tell>");
	Plugin.ChatType = 13;
	Log.AddSystem(Plugin);
	const FAcChatLogLine& Line = Log.GetLines().Last();
	TestEqual(TEXT("the log shows the label"), Line.Line, FString(TEXT("<{ GoArrow }> Update? Update Now")));
	TestTrue(TEXT("and keeps the link"), Line.Links.Num() == 1 && Line.Links[0].Text == TEXT("GoArrow_ChatCommand") &&
		Line.Line.Mid(Line.Links[0].Start, Line.Links[0].Length) == TEXT("Update Now"));
	TestEqual(TEXT("in the plugin's colour"), Line.ChatType, 13);

	FAcUiSystemMessage Said;
	Said.Text = TEXT("Ann says, \"<Tell:IIDString:1:x>a<\\Tell>\"");
	Said.SpeakerName = TEXT("Ann");
	Said.SpeakerStart = 0;
	Said.SpeakerLength = 3;
	Log.AddSystem(Said);
	TestTrue(TEXT("a line with a speaker is left as written"), Log.GetLines().Last().Links.IsEmpty() &&
		Log.GetLines().Last().Line == Said.Text);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChatLinksClickTest,
	"Mattekar.UI.Chat.Links.Click",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChatLinksClickTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: the chat link checks are skipped"));
		return true;
	}
	AcChatDragTests::FDragFixture Fixture;
	UAcChatWidget* Chat = Fixture.Chat();
	if (!TestNotNull(TEXT("Chat"), Chat))
	{
		return false;
	}
	TArray<FAcChatLink> Clicked;
	Fixture.Domain->SetLinkClickForTests([&Clicked](const FAcChatLink& Link)
	{
		Clicked.Add(Link);
		return true;
	});
	FAcUiSystemMessage Plugin;
	Plugin.Text = TEXT("[VTank] To use Alinco, <Tell:IIDString:0:vt3:setalinco>click here<\\\\Tell>.");
	Fixture.Model->OnSystemMessage.Broadcast(Plugin);
	Fixture.Settle(Chat);

	int32 Index = INDEX_NONE;
	for (int32 Candidate = 0; Candidate < Chat->GetShownLineCount(); ++Candidate)
	{
		FString Text;
		FLinearColor Color;
		if (Chat->GetShownLine(Candidate, Text, Color) && Text.StartsWith(TEXT("[VTank]")))
		{
			Index = Candidate;
		}
	}
	UAcChatLineText* Line = Index != INDEX_NONE
		? Cast<UAcChatLineText>(Chat->FindLogLine(FString::Printf(TEXT("ChatLogLine%d"), Index))) : nullptr;
	if (!TestTrue(TEXT("the plugin's line"), Line != nullptr && Line->HasLinks()))
	{
		return false;
	}
	const FGeometry& Geometry = Line->GetCachedGeometry();
	TArray<FSlateRect> Rects;
	Line->GetLinkRects(Geometry, Rects);
	if (!TestEqual(TEXT("the link is laid out on one row"), Rects.Num(), 1))
	{
		return false;
	}
	const FVector2D OnLink(Geometry.LocalToAbsolute(FVector2D(Rects[0].GetCenter())));
	const FVector2D OffLink(Geometry.LocalToAbsolute(FVector2D(Rects[0].Left * 0.5f, Rects[0].GetCenter().Y)));
	int32 Link = INDEX_NONE;
	TestEqual(TEXT("the point is on the link"), Chat->FindLinkAt(OnLink, Link), Index);
	TestEqual(TEXT("and off it, not"), Chat->FindLinkAt(OffLink, Link), static_cast<int32>(INDEX_NONE));

	const auto Press = [Chat](const FVector2D& At, bool bDown)
	{
		TSet<FKey> Held;
		if (bDown)
		{
			Held.Add(EKeys::LeftMouseButton);
		}
		const FPointerEvent Event(0, At, At, Held, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		return bDown ? Chat->NativeOnMouseButtonDown(Chat->GetCachedGeometry(), Event)
			: Chat->NativeOnMouseButtonUp(Chat->GetCachedGeometry(), Event);
	};
	Press(OnLink, true);
	Press(OnLink, false);
	TestTrue(TEXT("a click on the link hands its id and text on"), Clicked.Num() == 1 && Clicked[0].Id == 0u &&
		Clicked[0].Text == TEXT("vt3:setalinco"));
	Press(OffLink, true);
	Press(OffLink, false);
	Press(OnLink, true);
	Press(OffLink, false);
	TestEqual(TEXT("a click off it, or a press released off it, clicks nothing"), Clicked.Num(), 1);

	// ac_ui reaches it: a left click on the line presses its first link; a line with no name or link is refused.
	AcUiPointer::FRequest Request;
	Request.WidgetName = FString::Printf(TEXT("ChatLogLine%d"), Index);
	AcUiPointer::FPlan Plan;
	TestNull(TEXT("ac_ui plans a click on the line's link"), AcUiPointer::PlanRequest(*Chat, Request, Plan));
	TestTrue(TEXT("at the link"), Plan.Points.Num() == 1 && Plan.Points[0].Equals(OnLink, 0.5));
	FAcUiSystemMessage Plain;
	Plain.Text = TEXT("Nothing to click here.");
	Fixture.Model->OnSystemMessage.Broadcast(Plain);
	Fixture.Settle(Chat);
	Request.WidgetName = TEXT("ChatLogLineLast");
	const TCHAR* Refusal = AcUiPointer::PlanRequest(*Chat, Request, Plan);
	TestEqual(TEXT("and refuses a line with none"), FString(Refusal ? Refusal : TEXT("")), FString(TEXT("not_clickable")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChatLinksCoordinatesParseTest,
	"Mattekar.UI.Chat.Links.Coordinates.Parse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChatLinksCoordinatesParseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TArray<FAcChatLink> Links;

	// All four quadrants and sign conventions (N/E positive, S/W negative).
	TestTrue(TEXT("S and E"), AcChatLinks::FindCoordinates(TEXT("61.4S, 82.5E"), Links) && Links.Num() == 1);
	if (Links.Num() == 1)
	{
		TestEqual(TEXT("kind is Coordinate"), Links[0].Kind, EAcChatLinkKind::Coordinate);
		TestEqual(TEXT("span covers coordinate"), FString(TEXT("61.4S, 82.5E")).Mid(Links[0].Start, Links[0].Length),
			FString(TEXT("61.4S, 82.5E")));
		TestEqual(TEXT("NS is -61.4"), Links[0].NorthSouth, -61.4);
		TestEqual(TEXT("EW is 82.5"), Links[0].EastWest, 82.5);
	}

	TestTrue(TEXT("N and W"), AcChatLinks::FindCoordinates(TEXT("12.34N, 56.78W"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == 12.34 && Links[0].EastWest == -56.78);
	TestTrue(TEXT("N and E"), AcChatLinks::FindCoordinates(TEXT("10.5N, 20.25E"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == 10.5 && Links[0].EastWest == 20.25);
	TestTrue(TEXT("S and W"), AcChatLinks::FindCoordinates(TEXT("33.6S, 42.2W"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == -33.6 && Links[0].EastWest == -42.2);

	// Case-insensitivity, spacing variants, integers, zeros, and world-extent bounds.
	TestTrue(TEXT("lowercase letters"), AcChatLinks::FindCoordinates(TEXT("61.4s, 82.5e"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == -61.4 && Links[0].EastWest == 82.5);
	TestTrue(TEXT("no space after comma"), AcChatLinks::FindCoordinates(TEXT("61.4S,82.5E"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == -61.4 && Links[0].EastWest == 82.5);
	TestTrue(TEXT("space without comma"), AcChatLinks::FindCoordinates(TEXT("61.4S 82.5E"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == -61.4 && Links[0].EastWest == 82.5);
	TestTrue(TEXT("optional space before compass letter"), AcChatLinks::FindCoordinates(TEXT("61.4 S, 82.5 E"), Links)
		&& Links.Num() == 1 && Links[0].NorthSouth == -61.4 && Links[0].EastWest == 82.5);
	TestTrue(TEXT("integer coordinates"), AcChatLinks::FindCoordinates(TEXT("42N, 33E"), Links) && Links.Num() == 1
		&& Links[0].NorthSouth == 42.0 && Links[0].EastWest == 33.0);
	TestTrue(TEXT("zero coordinates normalize -0.0 to 0.0"), AcChatLinks::FindCoordinates(TEXT("0.0S, 0.0W"), Links)
		&& Links.Num() == 1 && Links[0].NorthSouth == 0.0 && !std::signbit(Links[0].NorthSouth)
		&& Links[0].EastWest == 0.0 && !std::signbit(Links[0].EastWest));
	TestTrue(TEXT("world boundary coordinates"), AcChatLinks::FindCoordinates(TEXT("101.9S, 102.0E"), Links)
		&& Links.Num() == 1 && Links[0].NorthSouth == -101.9 && Links[0].EastWest == 102.0);
	TestTrue(TEXT("spaced dash after coordinate still matches"),
		AcChatLinks::FindCoordinates(TEXT("61.4S, 82.5E - Holtburg"), Links)
		&& Links.Num() == 1 && Links[0].NorthSouth == -61.4 && Links[0].EastWest == 82.5);

	// Surrounding punctuation and multiple coordinates in one line.
	const FString Multi(TEXT("Run from (10.5N, 20.2E) to 61.4S, 82.5W."));
	TestTrue(TEXT("two coordinates on one line without punctuation"), AcChatLinks::FindCoordinates(Multi, Links)
		&& Links.Num() == 2);
	if (Links.Num() == 2)
	{
		TestEqual(TEXT("first span"), Multi.Mid(Links[0].Start, Links[0].Length), FString(TEXT("10.5N, 20.2E")));
		TestEqual(TEXT("first NS"), Links[0].NorthSouth, 10.5);
		TestEqual(TEXT("first EW"), Links[0].EastWest, 20.2);
		TestEqual(TEXT("second span"), Multi.Mid(Links[1].Start, Links[1].Length), FString(TEXT("61.4S, 82.5W")));
		TestEqual(TEXT("second NS"), Links[1].NorthSouth, -61.4);
		TestEqual(TEXT("second EW"), Links[1].EastWest, -82.5);
	}

	// False-positive rejection on ordinary text and malformed coordinates.
	const TCHAR* NonCoordinates[] = {
		TEXT("Hello there."),
		TEXT("You hit Drudge Skulker for 61 points of slashing damage."),
		TEXT("Level 50, 2000 XP, 10s cooldown"),
		TEXT("In 10 s, everyone move west."),
		TEXT("Wait 5s, 2e5 damage"),
		TEXT("Wait 5s, 2e-5 damage"),
		TEXT("Wait 5s, 2e+5 damage"),
		TEXT("61.4S, 82.5E-3"),
		TEXT("61.4S, 82.5E+3"),
		TEXT("82.5E, 61.4S"),
		TEXT("10.0N, 20.0S"),
		TEXT("10.0E, 20.0W"),
		TEXT("150.0S, 82.5E"),
		TEXT("61.4S, 200.0E"),
		TEXT("-61.4S, 82.5E"),
		TEXT("61.4S, -82.5E"),
		TEXT("61.S, 82.5E"),
		TEXT("1.2.3S, 4.5E"),
		TEXT("foo61.4S, 82.5E"),
		TEXT("61.4S, 82.5East"),
		TEXT("61.4S, 82.5E2"),
		TEXT("61.4S, 82.5E.com"),
		TEXT("61.4S,, 82.5E"),
		TEXT("61.4S,\n82.5E"),
		TEXT("61.4S"),
		TEXT("61.4S82.5E"),
	};
	for (const TCHAR* Sample : NonCoordinates)
	{
		TestFalse(FString::Printf(TEXT("no false positive on \"%s\""), Sample),
			AcChatLinks::FindCoordinates(Sample, Links));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcChatLinksCoordinatesLogAndClickTest,
	"Mattekar.UI.Chat.Links.Coordinates.Click",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcChatLinksCoordinatesLogAndClickTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// Log integration: system line, speaker line with bracketing + timestamp, and no duplication on plugin link.
	FAcChatLog Log;
	FAcUiChatMessage Speech;
	Speech.SenderName = TEXT("Ann");
	Speech.SenderIid = 0x50000001;
	Speech.Text = TEXT("Meet at 61.4S, 82.5E!");
	Log.AddChat(Speech);
	Log.SetNewestArrivalTimestamp(FDateTime(2026, 12, 15, 5, 6, 7));
	const FAcChatLogLine Decorated = Log.GetLines().Last().WithTimestamp().WithBracketedSpeaker();
	TestEqual(TEXT("speaker line keeps its coordinate link"), Decorated.Links.Num(), 1);
	if (Decorated.Links.Num() == 1)
	{
		TestEqual(TEXT("timestamp and speaker brackets shift the span accurately"),
			Decorated.Line.Mid(Decorated.Links[0].Start, Decorated.Links[0].Length),
			FString(TEXT("61.4S, 82.5E")));
		TestEqual(TEXT("NS is -61.4"), Decorated.Links[0].NorthSouth, -61.4);
		TestEqual(TEXT("EW is 82.5"), Decorated.Links[0].EastWest, 82.5);
	}

	FAcUiSystemMessage GoArrowLine;
	GoArrowLine.Text = TEXT("<Tell:IIDString:110011:12.34N, 56.78E>12.34N, 56.78E<\\Tell> near 61.4S, 82.5E");
	Log.AddSystem(GoArrowLine);
	const FAcChatLogLine& Mixed = Log.GetLines().Last();
	TestEqual(TEXT("plugin coordinate link is not duplicated while plain coordinate beside it is added"), Mixed.Links.Num(), 2);
	if (Mixed.Links.Num() == 2)
	{
		TestEqual(TEXT("first is plugin link"), Mixed.Links[0].Kind, EAcChatLinkKind::Plugin);
		TestEqual(TEXT("second is coordinate link"), Mixed.Links[1].Kind, EAcChatLinkKind::Coordinate);
		TestEqual(TEXT("second NS"), Mixed.Links[1].NorthSouth, -61.4);
		TestEqual(TEXT("second EW"), Mixed.Links[1].EastWest, 82.5);
	}

	if (!FApp::CanEverRender())
	{
		AddWarning(TEXT("No renderer: the coordinate click widget checks are skipped"));
		return true;
	}
	AcChatDragTests::FDragFixture Fixture;
	UAcChatWidget* Chat = Fixture.Chat();
	if (!TestNotNull(TEXT("Chat"), Chat))
	{
		return false;
	}
	TArray<FAcChatLink> Clicked;
	Fixture.Domain->SetLinkClickForTests([&Clicked](const FAcChatLink& Link)
	{
		Clicked.Add(Link);
		return true;
	});
	FAcUiSystemMessage Notice;
	Notice.Text = TEXT("Portal is at 61.4S, 82.5E.");
	Fixture.Model->OnSystemMessage.Broadcast(Notice);
	Fixture.Settle(Chat);

	UAcChatLineText* Line = Cast<UAcChatLineText>(Chat->FindLogLine(TEXT("ChatLogLineLast")));
	if (!TestTrue(TEXT("the coordinate line has a link"), Line != nullptr && Line->HasLinks()))
	{
		return false;
	}
	const FGeometry& Geometry = Line->GetCachedGeometry();
	TArray<FSlateRect> Rects;
	Line->GetLinkRects(Geometry, Rects);
	if (!TestEqual(TEXT("coordinate link laid out on one row"), Rects.Num(), 1))
	{
		return false;
	}
	const FVector2D OnLink(Geometry.LocalToAbsolute(FVector2D(Rects[0].GetCenter())));
	const auto Press = [Chat](const FVector2D& At, bool bDown)
	{
		TSet<FKey> Held;
		if (bDown)
		{
			Held.Add(EKeys::LeftMouseButton);
		}
		const FPointerEvent Event(0, At, At, Held, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		return bDown ? Chat->NativeOnMouseButtonDown(Chat->GetCachedGeometry(), Event)
			: Chat->NativeOnMouseButtonUp(Chat->GetCachedGeometry(), Event);
	};
	Press(OnLink, true);
	Press(OnLink, false);
	TestTrue(TEXT("clicking the coordinate delivers (-61.4, 82.5)"), Clicked.Num() == 1
		&& Clicked[0].Kind == EAcChatLinkKind::Coordinate
		&& Clicked[0].NorthSouth == -61.4 && Clicked[0].EastWest == 82.5);
	return true;
}

#endif
