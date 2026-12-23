#include "AcLayoutProfileStore.h"
#include "AcLobbyStore.h"
#include "AcLocalSettingsScope.h"
#include "AcTestScratch.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

// #8052: a layout copied from another account on this machine, and the machine's layout for new accounts. Every
// test works under its own directory in the automation transient folder.

namespace AcLayoutProfileAccountsTests
{
	constexpr uint32 GidSource = 0x50000101u;
	constexpr uint32 GidTarget = 0x50000201u;
	const TCHAR* const SourceToken = TEXT("v1-00000000000000aa");
	const TCHAR* const TargetToken = TEXT("v1-00000000000000bb");

	struct FRoot
	{
		FString Path = FPaths::Combine(AcTestScratch::Dir(), TEXT("LayoutProfileAccounts"),
			FGuid::NewGuid().ToString(EGuidFormats::Digits));
		~FRoot() { IFileManager::Get().DeleteDirectory(*Path, false, true); }
	};

	static FAcLocalAccountScope Scope(const TCHAR* Token)
	{
		FAcLocalAccountScope Result;
		Result.Token = Token;
		Result.bWritable = true;
		return Result;
	}

	static FString LayoutFile(const FString& Root, const TCHAR* Token, const FString& Name)
	{
		return FPaths::Combine(Root, TEXT("Accounts"), Token, TEXT("Layout"), Name);
	}

	static FString CharacterName(uint32 Gid)
	{
		return FString::Printf(TEXT("%08X.json"), Gid);
	}

	static void WriteText(const FString& Path, const FString& Text)
	{
		FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	static FString ReadText(const FString& Path)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *Path);
		return Text;
	}

	static bool ParseFile(const FString& Path, FAcLayoutDocument& OutDocument)
	{
		const FTCHARToUTF8 Utf8(*ReadText(Path));
		FString Error;
		return AcLayoutProfileFormat::Parse(TArrayView<const uint8>(reinterpret_cast<const uint8*>(Utf8.Get()),
			Utf8.Length()), OutDocument, Error);
	}

	/** A v1 document: Panels is the `panels` object's members, Tail any more top-level members. */
	static FString Document(const TCHAR* Panels, const TCHAR* Tail = TEXT(""))
	{
		return FString::Printf(TEXT("{\"schema\":\"mattekar.ui.layout\",\"version\":1,\"panels\":{%s}%s}"), Panels, Tail);
	}

	static double AnchorX(const FAcLayoutDocument& Document, const TCHAR* Id)
	{
		const FAcLayoutEntry* Entry = Document.Panels.Find(Id);
		return Entry != nullptr && Entry->bHasAnchor ? Entry->Anchor.X : -1.0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLayoutProfileCopyFromOtherAccountTest,
	"Mattekar.UI.LayoutProfile.CopyFromOtherAccount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLayoutProfileCopyFromOtherAccountTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcLayoutProfileAccountsTests;
	FRoot Root;
	// Account A: Ander moved the Map and follows A's default for the Radar.
	const FString SourceDefault = Document(TEXT("\"Radar\":{\"anchor\":[0.10,0.8]}"));
	const FString SourceCharacter = Document(TEXT("\"Map\":{\"anchor\":[0.40,0.5]}"),
		TEXT(",\"inherits\":true,\"character\":\"Ander\""));
	WriteText(LayoutFile(Root.Path, SourceToken, TEXT("default.json")), SourceDefault);
	WriteText(LayoutFile(Root.Path, SourceToken, CharacterName(GidSource)), SourceCharacter);
	// Account B's own default places the Radar and the Chat elsewhere.
	WriteText(LayoutFile(Root.Path, TargetToken, TEXT("default.json")),
		Document(TEXT("\"Radar\":{\"anchor\":[0.90,0.8]},\"Chat\":{\"anchor\":[0.70,0.9]}")));

	FAcLayoutProfileStore Store;
	Store.SetRoot(Root.Path);
	Store.Activate(Scope(TargetToken), GidTarget);
	Store.SetCharacterName(TEXT("Bel"), 0.0);
	TestTrue(TEXT("this account's own list has no one"), Store.ListCharacterProfiles().IsEmpty());
	TMap<FString, FString> Names;
	Names.Add(SourceToken, TEXT("Main"));
	const TArray<FAcLayoutCharacterProfile> Others = Store.ListOtherAccountProfiles(Names);
	if (!TestEqual(TEXT("the other account's character is offered"), Others.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("by its name"), Others[0].Name, FString(TEXT("Ander")));
	TestEqual(TEXT("and its account's name"), Others[0].AccountName, FString(TEXT("Main")));
	TestEqual(TEXT("an unnamed account has no name to show"),
		Store.ListOtherAccountProfiles(TMap<FString, FString>())[0].AccountName, FString());

	FString Error;
	TestFalse(TEXT("an unsafe account is refused"), Store.CopyFromCharacter(GidSource, Error, TEXT("..\\x")));
	TestTrue(TEXT("the copy runs"), Store.CopyFromCharacter(GidSource, Error, Others[0].AccountToken));
	FAcLayoutDocument Copied;
	if (TestTrue(TEXT("Bel's file is written"),
		ParseFile(LayoutFile(Root.Path, TargetToken, CharacterName(GidTarget)), Copied)))
	{
		TestEqual(TEXT("with Ander's own Map"), AnchorX(Copied, TEXT("Map")), 0.40);
		TestEqual(TEXT("and the Radar Ander followed from A's default"), AnchorX(Copied, TEXT("Radar")), 0.10);
		TestFalse(TEXT("and it no longer follows B's default"), Copied.bInherits);
		TestEqual(TEXT("named for Bel"), Copied.Character, FString(TEXT("Bel")));
	}
	TestNull(TEXT("so B's Chat does not leak in"), Store.Find(TEXT("Chat")));
	TestEqual(TEXT("the source's file is unchanged"),
		ReadText(LayoutFile(Root.Path, SourceToken, CharacterName(GidSource))), SourceCharacter);
	TestEqual(TEXT("and its default"), ReadText(LayoutFile(Root.Path, SourceToken, TEXT("default.json"))), SourceDefault);
	Store.Deactivate();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLayoutProfileNewAccountDefaultTest,
	"Mattekar.UI.LayoutProfile.NewAccountDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLayoutProfileNewAccountDefaultTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace AcLayoutProfileAccountsTests;
	FRoot Root;
	WriteText(LayoutFile(Root.Path, SourceToken, CharacterName(GidSource)),
		Document(TEXT("\"Radar\":{\"anchor\":[0.25,0.8]}"), TEXT(",\"inherits\":false,\"character\":\"Ander\"")));
	// An account already in use: it has a character layout and no default.
	const TCHAR* const ExistingToken = TEXT("v1-00000000000000cc");
	WriteText(LayoutFile(Root.Path, ExistingToken, CharacterName(0x50000301u)),
		Document(TEXT("\"Map\":{\"anchor\":[0.50,0.5]}"), TEXT(",\"character\":\"Cyr\"")));

	FAcLayoutProfileStore Store;
	Store.SetRoot(Root.Path);
	// An account played before any seed existed, that never saved a layout.
	const TCHAR* const PlayedToken = TEXT("v1-00000000000000ee");
	Store.Activate(Scope(PlayedToken), 0x50000501u);
	Store.Deactivate();
	Store.Activate(Scope(SourceToken), GidSource);
	TestFalse(TEXT("no layout for new accounts at first"), Store.HasNewAccountDefault());
	FString Error;
	TestTrue(TEXT("Ander's layout becomes the one for new accounts"), Store.SaveAsNewAccountDefault(Error));
	TestTrue(TEXT("and it is set"), Store.HasNewAccountDefault());
	Store.Deactivate();

	// A new account starts from it.
	Store.Activate(Scope(TargetToken), GidTarget);
	TestTrue(TEXT("a new account's character follows it"), Store.Find(TEXT("Radar")) != nullptr &&
		FMath::IsNearlyEqual(Store.Find(TEXT("Radar"))->Anchor.X, 0.25));
	FAcLayoutDocument Seeded;
	TestTrue(TEXT("as its account default, written"),
		ParseFile(LayoutFile(Root.Path, TargetToken, TEXT("default.json")), Seeded) &&
		FMath::IsNearlyEqual(AnchorX(Seeded, TEXT("Radar")), 0.25) && Seeded.Character.IsEmpty());
	Store.Deactivate();

	// An account played before never takes it, with or without a layout of its own.
	Store.Activate(Scope(PlayedToken), 0x50000501u);
	TestNull(TEXT("an account played before keeps the game default"), Store.Find(TEXT("Radar")));
	Store.Deactivate();
	Store.Activate(Scope(ExistingToken), 0x50000301u);
	TestNull(TEXT("an account in use keeps its own layout"), Store.Find(TEXT("Radar")));
	TestFalse(TEXT("and gets no default from it"),
		FPaths::FileExists(LayoutFile(Root.Path, ExistingToken, TEXT("default.json"))));
	TestTrue(TEXT("Clear runs"), Store.ClearNewAccountDefault(Error));
	TestFalse(TEXT("and nothing is set"), Store.HasNewAccountDefault());
	Store.Deactivate();

	// Cleared, the next new account starts from the game default.
	const TCHAR* const LaterToken = TEXT("v1-00000000000000dd");
	Store.Activate(Scope(LaterToken), 0x50000401u);
	TestNull(TEXT("a later new account starts from the game default"), Store.Find(TEXT("Radar")));
	Store.Deactivate();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLobbyAccountScopeNamesTest,
	"Mattekar.UI.LayoutProfile.LobbyAccountNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLobbyAccountScopeNamesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FAcLobbyState State;
	FAcLobbyServer& Server = State.Servers.AddDefaulted_GetRef();
	Server.Name = TEXT("Home");
	Server.Host = TEXT("play.example.org");
	Server.Port = 9000;
	FAcLobbyAccount& Aliased = State.Accounts.AddDefaulted_GetRef();
	Aliased.Alias = TEXT("Main");
	Aliased.UserName = TEXT("SomeLogin");
	FAcLobbyAccount& Plain = State.Accounts.AddDefaulted_GetRef();
	Plain.UserName = TEXT("Alt");
	TMap<FString, FString> Names = AcLobbyStore::DescribeAccountScopes(State);
	// The login's scope, as the lobby derives it at login (the user name's case does not matter).
	TestEqual(TEXT("an aliased account shows its alias"),
		Names.FindRef(AcLocalSettingsScope::DeriveAccountScope(TEXT("play.example.org"), 9000, TEXT("somelogin"))),
		FString(TEXT("Main")));
	TestEqual(TEXT("another its user name"),
		Names.FindRef(AcLocalSettingsScope::DeriveAccountScope(TEXT("play.example.org"), 9000, TEXT("Alt"))),
		FString(TEXT("Alt")));
	FAcLobbyServer& Second = State.Servers.AddDefaulted_GetRef();
	Second.Name = TEXT("Test");
	Second.Host = TEXT("127.0.0.1");
	Second.Port = 9000;
	Names = AcLobbyStore::DescribeAccountScopes(State);
	TestEqual(TEXT("with two servers the server is named"),
		Names.FindRef(AcLocalSettingsScope::DeriveAccountScope(TEXT("127.0.0.1"), 9000, TEXT("Alt"))),
		FString(TEXT("Alt on Test")));
	return true;
}

#endif
