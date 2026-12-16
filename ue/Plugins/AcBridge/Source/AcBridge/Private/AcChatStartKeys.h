#pragma once

#include "GenericPlatform/GenericApplication.h"
#include "HAL/Platform.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class IInputProcessor;
class UAcChatDomain;
struct FKey;
struct FKeyEvent;

/**
 * Review C9-3: "/" and "@" pressed over the world open the chat entry and type themselves there. #8569: each is a
 * catalogued action (ui.chat_start_slash, ui.chat_start_at) whose default chord is the layout key
 * (AcInputKeys::TypedSlash / TypedAt): whichever key types the character on the player's own keyboard layout (Shift+2
 * types "@" on a US layout, AltGr+Q on a German one). A key the player bound exactly to another action stays that
 * action's. Unbound, the key reaches the game; bound to another key, that key opens the entry with the character.
 */
namespace AcChatStartKeys
{
	/** The characters that open the entry. */
	inline constexpr TCHAR Characters[] = {TEXT('/'), TEXT('@')};

	/** Character's start action ("/" ui.chat_start_slash, "@" ui.chat_start_at); NAME_None for any other. */
	FName ActionOf(TCHAR Character);
	/** Character's layout key, its action's default chord (AcInputKeys::TypedSlash / TypedAt). */
	const FKey& LayoutKeyOf(TCHAR Character);

	/** How a keyboard layout types a character: its virtual key and the modifiers held for it. */
	struct FScan
	{
		uint32 VirtualKey = 0u;
		bool bShift = false;
		bool bControl = false;
		bool bAlt = false;

		bool IsValid() const { return VirtualKey != 0u; }
	};

	/**
	 * Decode a VkKeyScanEx result: the low byte is the virtual key, the high byte the shift state (1
	 * Shift, 2 Ctrl, 4 Alt; AltGr is Ctrl+Alt). -1, or a shift state with any other bit, is no key.
	 */
	FScan DecodeScan(int16 Result);
	/** A key-down of KeyCode (its virtual key) with Modifiers types Scan's character: the same key, exactly its modifiers. */
	bool Matches(const FScan& Scan, uint32 KeyCode, const FModifierKeysState& Modifiers);
	/** The start character Event types on the current keyboard layout, or 0 (none, or not Windows). */
	TCHAR FindTypedCharacter(const FKeyEvent& Event);
	/**
	 * Tests: read the keyboard layout through Scan (a character's VkKeyScanEx result) instead of the OS's, until it is
	 * set back to an empty function.
	 */
	void SetLayoutForTesting(TFunction<int16(TCHAR)> Scan);
	/** The input preprocessor that hands a start key's down and up to Domain (HandleStartKeyDown / Up), last in line. */
	TSharedRef<IInputProcessor> MakeWatcher(UAcChatDomain& Domain);
}
