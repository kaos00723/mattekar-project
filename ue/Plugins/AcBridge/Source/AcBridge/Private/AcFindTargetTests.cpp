#include "AcFindTarget.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

static AcFindTarget::FCandidate MakeCandidate(int64 Iid, const TCHAR* Name, double Meters)
{
	AcFindTarget::FCandidate Candidate;
	Candidate.ObjectIid = Iid;
	Candidate.Name = Name;
	Candidate.Relative = FVector(0.0, Meters, 0.0);
	return Candidate;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetWatchListTest,
	"Mattekar.UI.FindTarget.WatchList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetWatchListTest::RunTest(const FString& Parameters)
{
	using namespace AcFindTarget;
	// find_target.md "Watch List": trimmed, case ignored, Exact or Contains, no duplicates of a kind, 128 names.
	TArray<FWatchName> List;
	TestEqual(TEXT("an empty name is refused"), Add(List, TEXT("   "), false), EAddResult::Empty);
	TestEqual(TEXT("a name is added"), Add(List, TEXT("  Drudge  "), false), EAddResult::Added);
	TestEqual(TEXT("trimmed"), List[0].Text, FString(TEXT("Drudge")));
	TestTrue(TEXT("on when added"), List[0].bEnabled);
	TestEqual(TEXT("the same text and kind is refused, case ignored"), Add(List, TEXT("drudge"), false),
		EAddResult::Duplicate);
	TestEqual(TEXT("the same text as Exact may join"), Add(List, TEXT("Drudge"), true), EAddResult::Added);
	TestEqual(TEXT("past 256 characters is refused"), Add(List, *FString::ChrN(257, TEXT('a')), false),
		EAddResult::TooLong);
	for (int32 Index = List.Num(); Index < MaxWatchNames; ++Index)
	{
		Add(List, *FString::Printf(TEXT("Name %d"), Index), false);
	}
	TestEqual(TEXT("the list holds 128"), List.Num(), MaxWatchNames);
	TestEqual(TEXT("a 129th is refused"), CanAdd(List, TEXT("Another"), false), EAddResult::Full);

	FWatchName Contains{TEXT("drud"), false, true};
	TestTrue(TEXT("contains, case ignored"), Matches(Contains, TEXT("Drudge Skulker")));
	FWatchName Exact{TEXT("Drudge Skulker"), true, true};
	TestTrue(TEXT("exact, case ignored"), Matches(Exact, TEXT("drudge skulker")));
	TestFalse(TEXT("exact wants the whole name"), Matches(Exact, TEXT("Drudge Skulker Lord")));
	FWatchName Off{TEXT("drud"), false, false};
	TestFalse(TEXT("an off name matches nothing"), Matches(Off, TEXT("Drudge")));

	TestEqual(TEXT("range steps of 5"), ClampDetectionRange(37), 35);
	TestEqual(TEXT("never under 5"), ClampDetectionRange(0), MinDetectionRange);
	TestEqual(TEXT("never past 240"), ClampDetectionRange(900), MaxDetectionRange);
	TestEqual(TEXT("whole meters rounded down"), FormatDistance(38.9), FString(TEXT("38 m")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetDocumentTest,
	"Mattekar.UI.FindTarget.Document",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetDocumentTest::RunTest(const FString& Parameters)
{
	using namespace AcFindTarget;
	TArray<FWatchName> List;
	Add(List, TEXT("Banderling"), false);
	Add(List, TEXT("Olthoi Soldier"), true);
	List[1].bEnabled = false;
	FOptions Options;
	Options.bWatch = false;
	Options.DetectionRange = 120;
	Options.bChatAlert = false;
	Options.NearbyOrder = ENearbyOrder::Name;
	Options.bExpandAll = true;
	Options.bShowPlayers = true;
	Options.bShowMonsters = true;
	Options.bShowOther = false;
	Options.bMarkInWorld = true;
	Options.bSoundAlert = true;
	Options.AlertVolume = 35;
	Options.SoundName = TEXT("bell.wav");
	Options.ChatTabId = TEXT("t0a1b2c3d");

	TArray<FWatchName> ReadList;
	FOptions ReadOptions;
	TestTrue(TEXT("its own document reads"), Decode(Encode(List, Options), ReadList, ReadOptions));
	TestTrue(TEXT("names, kinds and on or off in order"), ReadList == List);
	TestTrue(TEXT("the options"), ReadOptions == Options);

	TestFalse(TEXT("not a document"), Decode(TEXT("watch everything"), ReadList, ReadOptions));
	TestTrue(TEXT("a failed read leaves the defaults"), ReadOptions == FOptions() && ReadList.IsEmpty());
	TestTrue(TEXT("an edited file still reads"), Decode(
		TEXT("{\"version\":1,\"options\":{\"range\":999},\"names\":[{\"text\":\" \"},{\"text\":\"Mite\"},")
		TEXT("{\"text\":\"mite\"},{\"exact\":true}]}"), ReadList, ReadOptions));
	TestEqual(TEXT("an out-of-range range is clamped"), ReadOptions.DetectionRange, MaxDetectionRange);
	TestEqual(TEXT("blank, duplicate and textless names are dropped"), ReadList.Num(), 1);
	TestTrue(TEXT("a file without Nearby's options keeps their defaults"),
		ReadOptions.NearbyOrder == ENearbyOrder::Relevance && !ReadOptions.bExpandAll && !ReadOptions.bShowPlayers &&
		!ReadOptions.bShowMonsters && ReadOptions.bShowOther);
	TestTrue(TEXT("and without the alert options keeps theirs: no marks, no sound, 70%, the default chime"),
		!ReadOptions.bMarkInWorld && !ReadOptions.bSoundAlert && ReadOptions.AlertVolume == DefaultAlertVolume &&
		ReadOptions.SoundName.IsEmpty());
	TestTrue(TEXT("an edited volume is clamped to a step"), Decode(
		TEXT("{\"version\":1,\"options\":{\"volume\":142}}"), ReadList, ReadOptions));
	TestEqual(TEXT("volume clamped"), ReadOptions.AlertVolume, MaxAlertVolume);
	TestEqual(TEXT("volume steps of 5"), ClampAlertVolume(37), 35);
	TestTrue(TEXT("an order this version does not know keeps the default"), Decode(
		TEXT("{\"version\":1,\"options\":{\"order\":\"loudest\"}}"), ReadList, ReadOptions));
	TestTrue(TEXT("unknown order"), ReadOptions.NearbyOrder == ENearbyOrder::Relevance);
	TestTrue(TEXT("a file without a chat tab reads"), Decode(TEXT("{\"version\":1,\"options\":{}}"), ReadList, ReadOptions));
	TestTrue(TEXT("and alerts go to Main Chat"), ReadOptions.ChatTabId.IsEmpty());
	TestTrue(TEXT("an edited chat tab that is no tab id reads"), Decode(
		TEXT("{\"version\":1,\"options\":{\"chat_tab\":\"../Main\"}}"), ReadList, ReadOptions));
	TestTrue(TEXT("and is dropped: Main Chat"), ReadOptions.ChatTabId.IsEmpty());
	TestFalse(TEXT("Main Chat writes no chat tab"), Encode(List, FOptions()).Contains(TEXT("chat_tab")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetDetectionTest,
	"Mattekar.UI.FindTarget.Detection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetDetectionTest::RunTest(const FString& Parameters)
{
	using namespace AcFindTarget;
	// find_target.md "Detection": in range, matching an on name, nearest first; new when unseen for 30 s or renamed.
	TArray<FWatchName> List;
	Add(List, TEXT("Mosswart"), false);
	FOptions Options;
	Options.DetectionRange = 100;
	FWatch Watch;
	TArray<FTarget> New;
	TArray<FCandidate> Candidates{
		MakeCandidate(3, TEXT("Mosswart Elder"), 60.0),
		MakeCandidate(1, TEXT("Mosswart"), 20.0),
		MakeCandidate(2, TEXT("Drudge"), 10.0),
		MakeCandidate(4, TEXT("Mosswart"), 150.0)};
	Watch.Look(0.0, Candidates, List, Options, New);
	TestEqual(TEXT("two targets in range"), Watch.GetTargets().Num(), 2);
	TestEqual(TEXT("nearest first"), Watch.GetTargets()[0].ObjectIid, int64(1));
	TestEqual(TEXT("both are new"), New.Num(), 2);

	Watch.Look(0.5, Candidates, List, Options, New);
	TestEqual(TEXT("seen again: nothing new"), New.Num(), 0);

	Candidates[1].Relative = FVector(0.0, 0.0, 120.0);
	Watch.Look(1.0, Candidates, List, Options, New);
	TestEqual(TEXT("height counts: 120 m up is out of range"), Watch.GetTargets().Num(), 1);
	Candidates[1].Relative = FVector(0.0, 20.0, 0.0);
	Watch.Look(20.0, Candidates, List, Options, New);
	TestEqual(TEXT("back within 30 s it is not new"), New.Num(), 0);

	Watch.Look(40.0, {}, List, Options, New);
	Watch.Look(71.0, Candidates, List, Options, New);
	TestEqual(TEXT("after 30 s away both are new again"), New.Num(), 2);

	Candidates[0].Name = TEXT("Mosswart Chieftain");
	Watch.Look(71.5, Candidates, List, Options, New);
	TestEqual(TEXT("a renamed target is new"), New.Num(), 1);

	Options.bWatch = false;
	Watch.Look(72.0, Candidates, List, Options, New);
	TestEqual(TEXT("with the watch off nothing is detected"), Watch.GetTargets().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcFindTargetAlertTest,
	"Mattekar.UI.FindTarget.Alert",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcFindTargetAlertTest::RunTest(const FString& Parameters)
{
	using namespace AcFindTarget;
	// find_target.md "Alerts": the nearest three, then "+k More"; one line a second, at most 8 waiting.
	TArray<FTarget> Targets;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		FTarget& Target = Targets.AddDefaulted_GetRef();
		Target.ObjectIid = Index + 1;
		Target.Name = FString::Printf(TEXT("Wasp %d"), Index + 1);
		Target.DistanceMeters = 10.5 + Index;
	}
	TestEqual(TEXT("one target"), FormatAlert(MakeArrayView(Targets).Left(1)),
		FString(TEXT("Target Detected: Wasp 1 (10 m)")));
	TestEqual(TEXT("five targets"), FormatAlert(Targets),
		FString(TEXT("Target Detected: Wasp 1 (10 m), Wasp 2 (11 m), Wasp 3 (12 m), +2 More")));
	TestEqual(TEXT("no targets, no line"), FormatAlert({}), FString());

	FAlertQueue Queue;
	for (int32 Index = 0; Index < 9; ++Index)
	{
		Queue.Push(FString::Printf(TEXT("Line %d"), Index));
	}
	TestEqual(TEXT("at most 8 wait"), Queue.Num(), MaxQueuedAlerts);
	FString Line;
	TestTrue(TEXT("the first goes at once"), Queue.Pop(100.0, Line));
	TestEqual(TEXT("a ninth dropped the oldest"), Line, FString(TEXT("Line 1")));
	TestFalse(TEXT("the next waits a second"), Queue.Pop(100.5, Line));
	TestTrue(TEXT("a second later it goes"), Queue.Pop(101.0, Line));
	Queue.Clear();
	TestFalse(TEXT("cleared"), Queue.Pop(200.0, Line));
	return true;
}

#endif
