#pragma once

#include "AcCore/AcPlayerDescription.h"
#include "AcCore/AcQualityMessages.h"

#include <optional>
#include <variant>

namespace AcCore
{
	enum class EPrivateQualityType : uint32_t
	{
		None = 0,
		Integer = PrivateUpdateIntMessageType,
		LongInteger = 0x02CF,
		Boolean = 0x02D1,
		Float = 0x02D3,
		String = 0x02D5,
		DataId = 0x02D7,
		InstanceId = 0x02D9,
		Position = 0x02DB,
		Skill = 0x02DD,
		SkillLevel = 0x02DF,
		SkillClass = 0x02E1,
		Attribute = 0x02E3,
		AttributeLevel = 0x02E5,
		Vital = 0x02E7,
		VitalLevel = 0x02E9,
	};

	// The public twins name their object: each is the private opcode plus one, with the object id before the key.
	enum class EPublicStatType : uint32_t
	{
		Skill = 0x02DE,
		SkillLevel = 0x02E0,
		SkillClass = 0x02E2,
		Attribute = 0x02E4,
		AttributeLevel = 0x02E6,
		Vital = 0x02E8,
		VitalLevel = 0x02EA,
	};

	struct FPrivateQualityUpdate
	{
		// A public update carries its private twin's type.
		EPrivateQualityType Type = EPrivateQualityType::None;
		uint8_t Timestamp = 0;
		// Set by a public update only; absent selects the local player.
		std::optional<uint32_t> ObjectId;
		uint32_t Key = 0;
		std::variant<std::monostate, uint32_t, int32_t, int64_t, FPlayerDescriptionAttribute,
			FPlayerDescriptionVital, FPlayerDescriptionSkill> Value;
	};

	// Accepts a GameEvent or a bare private quality or public stat update. See re/wire/shadow-state.md.
	bool DecodePrivateQualityUpdate(const uint8_t* Bytes, size_t Size, FPrivateQualityUpdate& OutUpdate);
}
