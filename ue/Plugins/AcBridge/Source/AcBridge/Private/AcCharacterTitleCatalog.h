#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

/** The title as the session's DATs name it, else the installed catalog; empty when neither does. */
FString AcFindCharacterTitleName(uint32 TitleId);
