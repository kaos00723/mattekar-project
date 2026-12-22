#pragma once

#include "AcCore/AcCoreApi.h"
#include <cstdint>
#include <string>

namespace AcCore
{
	struct FPublicWeenieDesc;

	// The material's name in the session's DATs, or in retail's; empty for a material neither has.
	AC_CORE_API std::string GetMaterialName(uint32_t MaterialType);
	AC_CORE_API std::string FormatItemDisplayName(const FPublicWeenieDesc& Description);
	// NAME_APPROPRIATE: for more than one, use the explicit plural or retail's literal s/es suffix,
	// with the same material composition. A count of zero or one keeps the singular.
	AC_CORE_API std::string FormatItemStackName(const FPublicWeenieDesc& Description, uint32_t Count);
}
