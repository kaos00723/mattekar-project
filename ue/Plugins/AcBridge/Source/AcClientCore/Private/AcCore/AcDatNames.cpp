#include "AcCore/AcDatNames.h"

#include "AcCore/AcDatContainer.h"
#include "AcCore/AcUiStrings.h"

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace AcCore
{
	static constexpr uint32_t MasterMapId = 0x25000000u;
	static constexpr uint32_t EnumMapperCategory = 1;

	static std::mutex GSessionNamesMutex;
	static std::shared_ptr<const FDatNames> GSessionNames;

	static bool ReadIdMap(const FDatContainer& PortalDat, uint32_t RecordId, FUiEnumIdMap& OutMap)
	{
		std::vector<uint8_t> Bytes;
		return RecordId && PortalDat.ReadBytes(RecordId, Bytes) && FUiEnumIdMap::Decode(Bytes.data(), Bytes.size(), OutMap);
	}

	static void ReplaceUnderscores(std::map<uint32_t, std::string>& Names)
	{
		for (auto& Entry : Names)
		{
			std::replace(Entry.second.begin(), Entry.second.end(), '_', ' ');
		}
	}

	// A mapper's own names, then those of the mapper it builds on.
	static std::map<uint32_t, std::string> ReadNames(const FDatContainer& PortalDat, uint32_t RecordId)
	{
		constexpr int MaximumDepth = 8;
		std::map<uint32_t, std::string> Names;
		for (int Depth = 0; RecordId && Depth < MaximumDepth; ++Depth)
		{
			std::vector<uint8_t> Bytes;
			std::map<uint32_t, std::string> Own;
			uint32_t BaseId = 0;
			if (!PortalDat.ReadBytes(RecordId, Bytes) || !DecodeEnumNames(Bytes.data(), Bytes.size(), Own, BaseId))
			{
				break;
			}
			Names.insert(Own.begin(), Own.end());
			RecordId = BaseId;
		}
		return Names;
	}

	FDatNames LoadDatNames(const FDatContainer& PortalDat)
	{
		constexpr uint32_t WeenieCategory = 0x10000001u;
		constexpr uint32_t SpellBackgroundCategory = 0x10000006u;
		constexpr uint32_t SpellOverlayCategory = 0x10000007u;
		constexpr uint32_t WeenieClassCategory = 0xCu;
		constexpr uint32_t MaterialsMap = 1;
		constexpr uint32_t TradeNotesMap = 10;
		constexpr uint32_t PyrealClassKey = 0x10000002u;
		constexpr uint32_t HeritageMapper = 0x10000002u;
		constexpr uint32_t CreatureTypeMapper = 0x10000005u;

		FDatNames Names;
		FUiEnumIdMap Master;
		if (!ReadIdMap(PortalDat, MasterMapId, Master))
		{
			return Names;
		}
		FUiEnumIdMap Map;
		if (ReadIdMap(PortalDat, Master.FindId(EnumMapperCategory), Map))
		{
			Names.Heritages = ReadNames(PortalDat, Map.FindId(HeritageMapper));
			ReplaceUnderscores(Names.Heritages);
			Names.CreatureTypes = ReadNames(PortalDat, Map.FindId(CreatureTypeMapper));
			ReplaceUnderscores(Names.CreatureTypes);
		}
		FUiEnumIdMap Materials;
		if (ReadIdMap(PortalDat, Master.FindId(WeenieCategory), Map))
		{
			if (ReadIdMap(PortalDat, Map.FindId(MaterialsMap), Materials))
			{
				Names.Materials = Materials.GetNames();
				ReplaceUnderscores(Names.Materials);
			}
			FUiEnumIdMap TradeNotes;
			if (ReadIdMap(PortalDat, Map.FindId(TradeNotesMap), TradeNotes))
			{
				for (const auto& [Value, WeenieClass] : TradeNotes.GetIds())
				{
					if (Value && WeenieClass)
					{
						Names.TradeNoteValues.emplace(WeenieClass, Value);
					}
				}
			}
		}
		if (ReadIdMap(PortalDat, Master.FindId(WeenieClassCategory), Map))
		{
			Names.PyrealClass = Map.FindId(PyrealClassKey);
		}
		if (ReadIdMap(PortalDat, Master.FindId(SpellBackgroundCategory), Map))
		{
			Names.SpellBackgrounds = Map.GetIds();
		}
		if (ReadIdMap(PortalDat, Master.FindId(SpellOverlayCategory), Map))
		{
			Names.SpellOverlays = Map.GetIds();
		}
		return Names;
	}

	std::map<uint32_t, std::u16string> LoadDatTitles(const FDatContainer& PortalDat, const FDatContainer& LanguageDat)
	{
		constexpr uint32_t StringTableCategory = 4;
		constexpr uint32_t TitleMapper = 0x10000006u;
		constexpr uint32_t TitleTable = 0x10000007u;

		std::map<uint32_t, std::u16string> Titles;
		FUiEnumIdMap Master;
		FUiEnumIdMap Mappers;
		FUiEnumIdMap Tables;
		FUiStringTable Table;
		std::vector<uint8_t> Bytes;
		if (!ReadIdMap(PortalDat, MasterMapId, Master) ||
			!ReadIdMap(PortalDat, Master.FindId(EnumMapperCategory), Mappers) ||
			!ReadIdMap(PortalDat, Master.FindId(StringTableCategory), Tables) ||
			!LanguageDat.ReadBytes(Tables.FindId(TitleTable), Bytes) ||
			!FUiStringTable::Decode(Bytes.data(), Bytes.size(), Table))
		{
			return Titles;
		}
		for (const auto& [Id, Token] : ReadNames(PortalDat, Mappers.FindId(TitleMapper)))
		{
			const FUiStringRow* Row = Id ? Table.FindRow(HashUiStringToken(Token)) : nullptr;
			std::u16string Title = Row ? RenderUiString(*Row) : std::u16string();
			if (!Title.empty())
			{
				Titles.emplace(Id, std::move(Title));
			}
		}
		return Titles;
	}

	void SetSessionDatNames(std::shared_ptr<const FDatNames> Names)
	{
		const std::lock_guard<std::mutex> Lock(GSessionNamesMutex);
		GSessionNames = std::move(Names);
	}

	std::shared_ptr<const FDatNames> GetSessionDatNames()
	{
		const std::lock_guard<std::mutex> Lock(GSessionNamesMutex);
		return GSessionNames;
	}

	static std::string FoldName(const std::string& Name)
	{
		std::string Folded;
		for (const char Character : Name)
		{
			if (Character >= 'A' && Character <= 'Z')
			{
				Folded.push_back(static_cast<char>(Character - 'A' + 'a'));
			}
			else if (Character != ' ' && Character != '\'' && Character != '-')
			{
				Folded.push_back(Character);
			}
		}
		return Folded;
	}

	std::string ChooseDatName(const std::map<uint32_t, std::string>& Names, uint32_t Id, const std::string& Known)
	{
		const auto Found = Names.find(Id);
		return Found == Names.end() || Found->second.empty() || FoldName(Found->second) == FoldName(Known) ? Known
			: Found->second;
	}
}
