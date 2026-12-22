#include "AcCore/AcPrivateQualities.h"

#include "AcCore/AcByteReader.h"
#include "AcCore/AcGameEnvelopes.h"
#include "AcCore/AcQualityMessages.h"
#include "AcPlayerAttributeReader.h"

namespace AcCore
{
	static bool IsPublicStat(uint32_t Opcode)
	{
		switch (static_cast<EPublicStatType>(Opcode))
		{
		case EPublicStatType::Skill:
		case EPublicStatType::SkillLevel:
		case EPublicStatType::SkillClass:
		case EPublicStatType::Attribute:
		case EPublicStatType::AttributeLevel:
		case EPublicStatType::Vital:
		case EPublicStatType::VitalLevel:
			return true;
		default:
			return false;
		}
	}

	bool DecodePrivateQualityUpdate(const uint8_t* Bytes, size_t Size, FPrivateQualityUpdate& OutUpdate)
	{
		OutUpdate = {};
		uint32_t Opcode = 0;
		if (!ReadMessageType(Bytes, Size, Opcode))
		{
			return false;
		}
		size_t Offset = 4;
		if (Opcode == GameEventMessageType)
		{
			FGameEventEnvelope Envelope{};
			if (!DecodeGameEventEnvelope(Bytes, Size, Envelope))
			{
				return false;
			}
			Opcode = Envelope.EventType;
			Offset = 16;
		}

		FPrivateQualityUpdate Update{};
		const bool bPublic = IsPublicStat(Opcode);
		Update.Type = static_cast<EPrivateQualityType>(bPublic ? Opcode - 1u : Opcode);
		if (Update.Type == EPrivateQualityType::Integer)
		{
			FPrivateUpdateInt Integer{};
			if (!DecodePrivateUpdateInt(Bytes, Size, Integer))
			{
				return false;
			}
			OutUpdate = {Update.Type, Integer.UpdateSequence, std::nullopt, Integer.QualityKey, Integer.Value};
			return true;
		}
		FByteReader Reader(Bytes + Offset, Size - Offset);
		if (!Reader.ReadU8(Update.Timestamp) || (bPublic && !Reader.ReadU32(Update.ObjectId.emplace())) ||
			!Reader.ReadU32(Update.Key))
		{
			return false;
		}
		switch (Update.Type)
		{
		case EPrivateQualityType::LongInteger:
			Reader.ReadI64(Update.Value.emplace<int64_t>());
			break;
		case EPrivateQualityType::Boolean:
			Reader.ReadI32(Update.Value.emplace<int32_t>());
			break;
		case EPrivateQualityType::Skill:
			ReadPlayerSkill(Reader, Update.Value.emplace<FPlayerDescriptionSkill>());
			break;
		case EPrivateQualityType::Attribute:
			ReadPlayerAttribute(Reader, Update.Value.emplace<FPlayerDescriptionAttribute>());
			break;
		case EPrivateQualityType::Vital:
			ReadPlayerVital(Reader, Update.Value.emplace<FPlayerDescriptionVital>());
			break;
		case EPrivateQualityType::SkillLevel:
		case EPrivateQualityType::SkillClass:
		case EPrivateQualityType::AttributeLevel:
		case EPrivateQualityType::VitalLevel:
			Reader.ReadU32(Update.Value.emplace<uint32_t>());
			break;
		default:
			return false;
		}
		if (Reader.HasFailed())
		{
			return false;
		}
		OutUpdate = Update;
		return true;
	}
}
