#pragma once

#include "AcCore/AcCoreApi.h"
#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace AcCore
{
	class FDatContainer;

	// The display names, spell icon layers and item classes retail looks up in the portal DAT's enum maps, which a server's DATs may
	// rename or extend. Each underscore of a name is a space, as retail shows it.
	struct FDatNames
	{
		std::map<uint32_t, std::string> Materials;
		std::map<uint32_t, std::string> Heritages;
		std::map<uint32_t, std::string> CreatureTypes;
		// Level bubbles by scarab level, and corner marks by kind, to 0x06 images.
		std::map<uint32_t, uint32_t> SpellBackgrounds;
		std::map<uint32_t, uint32_t> SpellOverlays;
		// What a Trade Note is worth, by its weenie class. Only these classes are Trade Notes to retail.
		std::map<uint32_t, uint32_t> TradeNoteValues;
		// The pyreal's weenie class, 0 when the DAT names none.
		uint32_t PyrealClass = 0;
		// The character titles, from LoadDatTitles.
		std::map<uint32_t, std::u16string> Titles;
	};

	// A map the DAT lacks or that does not decode stays empty.
	AC_CORE_API FDatNames LoadDatNames(const FDatContainer& PortalDat);

	// The character titles: the portal DAT names a string for each, which the language DAT holds.
	AC_CORE_API std::map<uint32_t, std::u16string> LoadDatTitles(const FDatContainer& PortalDat,
		const FDatContainer& LanguageDat);

	// The names of the DATs the current session plays with; null before one enters the world. Any thread may read
	// them while the session sets them.
	AC_CORE_API void SetSessionDatNames(std::shared_ptr<const FDatNames> Names);
	AC_CORE_API std::shared_ptr<const FDatNames> GetSessionDatNames();

	// Known, unless Names has another word for Id. The DAT writes some names plainer than we show them ("Gharundim",
	// "Gearknight"), so one that differs only in case, spaces or punctuation is the same word.
	AC_CORE_API std::string ChooseDatName(const std::map<uint32_t, std::string>& Names, uint32_t Id, const std::string& Known);
}
