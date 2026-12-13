#pragma once

#include "Containers/UnrealString.h"

// Proton and Wine (Linux players run the Windows build through vkd3d-proton). A Proton player's OS reads as
// Windows 10, so feedback reports name the Wine version (MATTEKAR-W, MATTEKAR-X).
namespace AcWineCompat
{
	/** The Wine version this process runs under (ntdll's wine_get_version), or empty when it runs on Windows. */
	FString GetWineVersion();
}
