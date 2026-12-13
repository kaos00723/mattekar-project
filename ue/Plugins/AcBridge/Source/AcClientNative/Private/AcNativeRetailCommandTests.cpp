#include "AcNativeGameplay.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcCore/AcHousingActions.h"
#include "AcCore/AcLoginMessages.h"
#include "AcCore/AcSocialActions.h"
#include "AcNativeLocalCommands.h"
#include "Misc/AutomationTest.h"

#include <initializer_list>

// #8173: retail chat commands native listed as retail routes but answered "unavailable in the native client".

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcNativeRetailCommandAuditTest,
	"Mattekar.NativeCore.Gameplay.RetailCommandAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcNativeRetailCommandAuditTest::RunTest(const FString& Parameters)
{
	// /chat and /notell set the global Speech (2) and Tell (3) squelch, as DoChatToggle and DoNoTell do.
	struct FToggleCase
	{
		const TCHAR* Input;
		bool bAdd;
		uint32 ChatType;
	};
	for (const FToggleCase& Case : {FToggleCase{TEXT("/chat on"), false, 2}, FToggleCase{TEXT("@CHAT OFF"), true, 2},
		FToggleCase{TEXT("/notell on"), true, 3}, FToggleCase{TEXT("/notell off"), false, 3},
		FToggleCase{TEXT("/notell maybe"), true, 3}})
	{
		FAcNativeSocialCommand Social;
		TestTrue(Case.Input, AcParseNativeSocialCommand(Case.Input, Social) &&
			Social.Kind == EAcNativeSocialCommandKind::Squelch && Social.Squelch.Kind == EAcNativeSquelchKind::Global &&
			Social.Squelch.UsageError.IsEmpty() && Social.Squelch.bAdd == Case.bAdd && Social.Squelch.ChatType == Case.ChatType);
	}
	const auto ToggleError = [](const TCHAR* Input)
	{
		FAcNativeSocialCommand Social;
		return AcParseNativeSocialCommand(Input, Social) ? Social.Squelch.UsageError : FString(TEXT("not parsed"));
	};
	TestEqual(TEXT("bare /chat"), ToggleError(TEXT("/chat")), FString(TEXT("Please specify if you want chat text on or off.")));
	TestEqual(TEXT("/chat with a wrong word"), ToggleError(TEXT("/chat maybe")), FString(TEXT("Please specify on or off.")));
	TestEqual(TEXT("/notell with two words"), ToggleError(TEXT("/notell on now")),
		FString(TEXT("Please specify if you want tells on or off.")));

	// /friends_add and /friends_remove are /friends add and remove; the forms without a name are local.
	FAcNativeSocialCommand Social;
	TestTrue(TEXT("/friends_add sends AddFriend"), AcParseNativeSocialCommand(TEXT("/friends_add Ivy Vale"), Social) &&
		Social.Kind == EAcNativeSocialCommandKind::Action && Social.Action.Type == AcCore::ESocialActionType::AddFriend &&
		Social.Action.Text == "Ivy Vale");
	TestTrue(TEXT("/friends_remove sends RemoveFriend"), AcParseNativeSocialCommand(TEXT("@Friends_Remove Ivy"), Social) &&
		Social.Action.Type == AcCore::ESocialActionType::RemoveFriend && Social.Action.Text == "Ivy");
	FAcNativeChatCommand Chat;
	const auto LocalReply = [this, &Chat](const TCHAR* Input, const TCHAR* Expected, uint32 ChatType = 0x1A)
	{
		FAcNativeSocialCommand Unused;
		TestTrue(FString::Printf(TEXT("%s answers locally and sends nothing"), Input),
			!AcParseNativeSocialCommand(Input, Unused) &&
			AcParseNativeChatCommand(Input, Chat) == EAcNativeGameplayResult::Queued && Chat.Local.IsSet() &&
			Chat.Local->Topic == Expected && Chat.Local->ChatType == ChatType && AcEncodeNativeChatCommand(7, Chat).empty());
	};
	LocalReply(TEXT("/friends_add"), TEXT("You must specify the name of the friend you wish to add."));
	LocalReply(TEXT("/friends add"), TEXT("You must specify the name of the friend you wish to add."));
	LocalReply(TEXT("/friends_remove"), TEXT("You must specify the name of the friend you wish to remove."));
	LocalReply(TEXT("/friends bogus"), TEXT("Invalid friends command specified."));
	LocalReply(TEXT("/ah now"), TEXT("This command takes no arguments!"));
	LocalReply(TEXT("/die now"), TEXT("Please see @help die for more information on how to use this command."));
	LocalReply(TEXT("@SpEaKeR,"), TEXT("This command is no longer in use, please see @allegiance officer."), 0);
	// The layout and render commands point at the settings that do their work in Mattekar.
	for (const TCHAR* Input : {TEXT("/saveui raid"), TEXT("@SAVEAUTOUI"), TEXT("/loadui"), TEXT("/loadautoui"),
		TEXT("/lockui"), TEXT("/render radius 10")})
	{
		TestTrue(FString::Printf(TEXT("%s points at the settings and sends nothing"), Input),
			AcParseNativeChatCommand(Input, Chat) == EAcNativeGameplayResult::Queued && Chat.Local.IsSet() &&
			Chat.Local->Kind == EAcNativeLocalCommand::Notice && Chat.Local->Topic.Contains(TEXT("Settings >")) &&
			AcEncodeNativeChatCommand(7, Chat).empty());
	}

	// /friends and /friends online print the list the server sent: online friends first, each group in wcscmp order.
	struct FFriendsCase
	{
		const TCHAR* Input;
		bool bOnlineOnly;
	};
	for (const FFriendsCase& Case : {FFriendsCase{TEXT("/friends"), false}, FFriendsCase{TEXT("@FRIENDS ONLINE"), true},
		FFriendsCase{TEXT("/friends old"), false}})
	{
		TestTrue(Case.Input, AcParseNativeChatCommand(Case.Input, Chat) == EAcNativeGameplayResult::Queued &&
			Chat.Local.IsSet() && Chat.Local->Kind == EAcNativeLocalCommand::Friends &&
			Chat.Local->bOnlineOnly == Case.bOnlineOnly && AcEncodeNativeChatCommand(7, Chat).empty());
	}
	const auto Friend = [](const char* Name, bool bOnline)
	{
		AcCore::FFriendData Data;
		Data.Name = Name;
		Data.Online = bOnline ? 1 : 0;
		return Data;
	};
	const auto ListFriends = [](const std::vector<AcCore::FFriendData>* Friends, bool bOnlineOnly)
	{
		FAcNativeLocalCommand List;
		List.Kind = EAcNativeLocalCommand::Friends;
		List.bOnlineOnly = bOnlineOnly;
		FAcNativeLocalContext Context;
		Context.Friends = Friends;
		TArray<FString> Texts;
		for (const FAcNativeGameplayText& Line : AcAnswerNativeLocalCommand(List, Context))
		{
			Texts.Add(Line.Text + (Line.ChatType == 0 && !Line.bScreen ? TEXT("") : TEXT(" [typed]")));
		}
		return FString::Join(Texts, TEXT("|"));
	};
	const std::vector<AcCore::FFriendData> Friends = {Friend("ivy", false), Friend("Bram", true), Friend("Ash", false),
		Friend("Zed", true)};
	TestEqual(TEXT("the whole list"), ListFriends(&Friends, false),
		FString(TEXT("Your friends:|  Bram (Online)|  Zed (Online)|  Ash|  ivy")));
	TestEqual(TEXT("the online list"), ListFriends(&Friends, true), FString(TEXT("Your friends:|  Bram (Online)|  Zed (Online)")));
	const std::vector<AcCore::FFriendData> Offline = {Friend("Ash", false)};
	TestEqual(TEXT("nobody online"), ListFriends(&Offline, true),
		FString(TEXT("Your friends:|  You have no friends that are online.")));
	const std::vector<AcCore::FFriendData> None;
	TestEqual(TEXT("an empty list"), ListFriends(&None, true), FString(TEXT("Your friends list is empty!")));
	TestEqual(TEXT("no list from the server yet"), ListFriends(nullptr, false), FString(TEXT("Your friends list is empty!")));
	const TArray<FAcNativeGameplayText> Speaker = AcAnswerNativeLocalCommand(
		AcNativeLocalNotice(TEXT("A line"), 0x1A), FAcNativeLocalContext{});
	TestTrue(TEXT("a notice prints its one line on screen"), Speaker.Num() == 1 && Speaker[0].Text == TEXT("A line") &&
		Speaker[0].ChatType == 0x1Au && Speaker[0].bScreen);

	// /allegiance ch is chat; /allegiance broadcast and br send what /ab sends.
	TestTrue(TEXT("/allegiance ch is the chat moderation command"),
		AcParseNativeSocialCommand(TEXT("/allegiance ch gag Ivy"), Social) &&
		Social.Action.Type == AcCore::ESocialActionType::SetAllegianceChatGag);
	FAcNativeChatCommand Broadcast;
	TestTrue(TEXT("/ab is the reference broadcast"), AcParseNativeChatCommand(TEXT("/ab Hello  all"), Broadcast) ==
		EAcNativeGameplayResult::Queued);
	const std::vector<uint8_t> Expected = AcEncodeNativeChatCommand(7, Broadcast);
	for (const TCHAR* Input : {TEXT("/allegiance broadcast Hello all"), TEXT("@ALL BR Hello   all")})
	{
		TestTrue(Input, !AcParseNativeSocialCommand(Input, Social) &&
			AcParseNativeChatCommand(Input, Chat) == EAcNativeGameplayResult::Queued &&
			!Expected.empty() && AcEncodeNativeChatCommand(7, Chat) == Expected);
	}
	TestTrue(TEXT("an empty broadcast is an invalid command"),
		AcParseNativeChatCommand(TEXT("/allegiance broadcast"), Chat) == EAcNativeGameplayResult::Queued &&
		Chat.Usage == EAcNativeChatUsage::InvalidRoom && AcEncodeNativeChatCommand(7, Chat).empty());

	// /house remove is boot; boot_all and remove_all boot everyone.
	TestTrue(TEXT("/house remove <name> boots that guest"),
		AcParseNativeChatCommand(TEXT("/house remove Someone  Else"), Chat) == EAcNativeGameplayResult::Queued &&
		AcEncodeNativeChatCommand(7, Chat) == AcCore::EncodeHousingManagement(7, AcCore::EHousingActionType::BootGuest, 0,
			"Someone Else"));
	for (const TCHAR* Input : {TEXT("/house boot_all"), TEXT("@HOU REMOVE_ALL ignored"), TEXT("/house remove -all")})
	{
		TestTrue(Input, AcParseNativeChatCommand(Input, Chat) == EAcNativeGameplayResult::Queued &&
			AcEncodeNativeChatCommand(7, Chat) == AcCore::EncodeHousingManagement(7, AcCore::EHousingActionType::BootAll));
	}

	// /die and /house abandon open their questions in every form retail accepts.
	const auto Asks = [](const TCHAR* Input, EAcNativeClientQuestionAction Expected)
	{
		const TOptional<EAcNativeClientQuestionAction> Question = AcParseNativeClientQuestion(Input);
		return Question.IsSet() && *Question == Expected;
	};
	for (const TCHAR* Input : {TEXT("/die"), TEXT("@DIE,"), TEXT(" /die ")})
	{
		TestTrue(Input, Asks(Input, EAcNativeClientQuestionAction::Suicide));
	}
	for (const TCHAR* Input : {TEXT("/house abandon"), TEXT("/hou ABANDON"), TEXT("@house   abandon now")})
	{
		TestTrue(Input, Asks(Input, EAcNativeClientQuestionAction::AbandonHouse));
	}
	for (const TCHAR* Input : {TEXT("/die now"), TEXT("/say /die"), TEXT("/house"), TEXT("/diet"), TEXT("die")})
	{
		TestFalse(FString::Printf(TEXT("%s asks nothing"), Input), AcParseNativeClientQuestion(Input).IsSet());
	}
	return true;
}

#endif
