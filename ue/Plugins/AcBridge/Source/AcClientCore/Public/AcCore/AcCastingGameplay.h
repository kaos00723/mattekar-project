#pragma once

#include "AcCore/AcCoreApi.h"
#include "AcCore/AcSpellRules.h"

#include <filesystem>

namespace AcCore
{
	class FShadowState;

	AC_CORE_API bool LoadPlayerSpellDat(const std::filesystem::path& DatDirectory, FSpellDat& OutDat);
	AC_CORE_API std::optional<FSpellTargetFacts> FindSpellTarget(const FShadowState& World, uint32_t Selection);

	// The by-ID rules for any spell in the installed tables: as in retail, the server refuses one the player has not learned.
	AC_CORE_API FSpellCastDecision PlanSpellCast(const FSpellDat& Dat, const FShadowState& World,
		uint32_t SpellId, uint32_t Selection, std::string_view AccountName);
}
