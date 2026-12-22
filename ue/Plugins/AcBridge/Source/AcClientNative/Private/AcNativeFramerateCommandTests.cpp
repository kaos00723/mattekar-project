#include "AcNativeGameplay.h"
#include "AcNativeLocalCommands.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeFramerateCommandTest,
	"Mattekar.NativeCore.Gameplay.LocalCommands.FrameRate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeFramerateCommandTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Line : {TEXT("/framerate"), TEXT("@FRAMERATE   "), TEXT("@fps"), TEXT("/FPS ")})
	{
		FAcNativeChatCommand Command;
		TestTrue(TEXT("The FPS toggle is accepted locally"),
			AcParseNativeChatCommand(Line, Command) == EAcNativeGameplayResult::Queued);
		if (TestTrue(TEXT("A local presentation command is retained"), Command.Local.IsSet()))
		{
			TestTrue(TEXT("No arguments requests a toggle"), Command.Local->Kind == EAcNativeLocalCommand::FrameRate &&
				!Command.Local->bHasArguments);
			TestTrue(TEXT("A toggle prints no chat line"), AcAnswerNativeLocalCommand(*Command.Local, {}).IsEmpty());
		}
		TestTrue(TEXT("No server action is encoded"), AcEncodeNativeChatCommand(1, Command).empty());
	}
	FAcNativeChatCommand BadArguments;
	AcParseNativeChatCommand(TEXT("/framerate on"), BadArguments);
	if (TestTrue(TEXT("Unexpected arguments stay local"), BadArguments.Local.IsSet()))
	{
		TestTrue(TEXT("Arguments cannot request a toggle"), BadArguments.Local->bHasArguments);
		const TArray<FAcNativeGameplayText> Lines = AcAnswerNativeLocalCommand(*BadArguments.Local, {});
		TestTrue(TEXT("Stock's usage notice is retained"), Lines.Num() == 1 &&
			Lines[0].Text == TEXT("Unexpected arguments to @framerate") && Lines[0].bScreen && Lines[0].ChatType == 0x1A);
	}
	TestTrue(TEXT("Bad arguments send no server action"), AcEncodeNativeChatCommand(1, BadArguments).empty());
	FAcNativeChatCommand Restart;
	AcParseNativeChatCommand(TEXT("/decal Restart "), Restart);
	TestTrue(TEXT("/decal restart stays local and prints nothing itself"), Restart.Local.IsSet()
		&& Restart.Local->Kind == EAcNativeLocalCommand::DecalRestart && AcAnswerNativeLocalCommand(*Restart.Local, {}).IsEmpty()
		&& AcEncodeNativeChatCommand(1, Restart).empty());
	FAcNativeChatCommand Usage;
	AcParseNativeChatCommand(TEXT("/decal"), Usage);
	TestTrue(TEXT("/decal alone prints its usage"), Usage.Local.IsSet() && Usage.Local->Kind == EAcNativeLocalCommand::Notice);
	FAcNativeChatCommand HelpFps;
	AcParseNativeChatCommand(TEXT("@help fps"), HelpFps);
	if (TestTrue(TEXT("@help fps stays local"), HelpFps.Local.IsSet()))
	{
		const TArray<FAcNativeGameplayText> Lines = AcAnswerNativeLocalCommand(*HelpFps.Local, {});
		TestTrue(TEXT("@help fps documents the @framerate entry"), Lines.Num() == 2 &&
			Lines[1].Text.Contains(TEXT("@framerate - ")));
	}
	return true;
}

#endif
