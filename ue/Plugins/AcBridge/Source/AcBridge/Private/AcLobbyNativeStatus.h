#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"

enum class EAcNativeSessionError : uint8;

namespace AcLobbyNativeStatus
{
FText DescribeError(EAcNativeSessionError Error);
/**
 * #8013: a server's boot text, explained when it says the player's DAT files lack where the server sends them (the
 * server's data files changed, say). CustomDatFolderName names the login's custom folder; empty for the retail one.
 * Any other boot text is shown as the server sent it.
 */
FText DescribeServerEnd(const FString& ServerText, const FString& CustomDatFolderName);
}
