#pragma once

#include "AcCore/AcPlayerDescription.h"

namespace AcCore
{
	class FByteReader;

	// bOutUntyped: the gameplay options archive holds a property of unknown type and no length to skip it by. The options
	// before that property are kept, and nothing after them can be read.
	bool ReadPlayerOptions(FByteReader& Reader, FPlayerDescriptionOptions& OutOptions,
		const FUiPropertyTypes* PropertyTypes = nullptr, bool* bOutUntyped = nullptr);
	bool AppendPlayerOptions(std::vector<uint8_t>& Message, const FPlayerDescriptionOptions& Options);
	bool ReadGameplayOptionsArchive(FByteReader& Reader, FPlayerDescriptionGameplayOptions& OutOptions,
		const FUiPropertyTypes* PropertyTypes = nullptr, bool* bOutUntyped = nullptr);
	bool AppendGameplayOptionsArchive(std::vector<uint8_t>& Bytes, const FPlayerDescriptionGameplayOptions& Options,
		bool bPreserveWire);
}
