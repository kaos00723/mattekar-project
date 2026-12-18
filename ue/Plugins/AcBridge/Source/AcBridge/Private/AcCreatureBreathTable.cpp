#include "AcCreatureBreathTable.h"

#include "AcBridgeLog.h"
#include "AcSpellTableParsing.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Interfaces/IPluginManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

static constexpr const TCHAR* AcCreatureBreathSchema = TEXT("mattekar.creature-breaths.v1");

static bool AcReadBreathDirection(const TArray<TSharedPtr<FJsonValue>>* Values, FVector& OutDirection)
{
	if (!Values || Values->Num() != 3)
	{
		return false;
	}
	double Components[3] = {0.0, 0.0, 0.0};
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (!(*Values)[Index]->TryGetNumber(Components[Index]) || !FMath::IsFinite(Components[Index]))
		{
			return false;
		}
	}
	const FVector Direction(Components[0], Components[1], Components[2]);
	if (Direction.SizeSquared() <= UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}
	OutDirection = Direction.GetSafeNormal();
	return true;
}

static bool AcReadBreathOffset(const TArray<TSharedPtr<FJsonValue>>* Values, FVector& OutOffset)
{
	if (!Values || Values->Num() != 3)
	{
		return false;
	}
	double Components[3] = {0.0, 0.0, 0.0};
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (!(*Values)[Index]->TryGetNumber(Components[Index]) || !FMath::IsFinite(Components[Index]) ||
			FMath::Abs(Components[Index]) > 5.0)
		{
			return false;
		}
	}
	OutOffset = FVector(Components[0], Components[1], Components[2]);
	return true;
}

bool FAcCreatureBreathTable::LoadFromString(const FString& Json, FString& OutError)
{
	Looks.Reset();
	Scripts.Reset();
	TSharedPtr<FJsonObject> Root;
	FString Schema;
	const TArray<TSharedPtr<FJsonValue>>* LookValues = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() ||
		!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != AcCreatureBreathSchema ||
		!Root->TryGetArrayField(TEXT("looks"), LookValues))
	{
		OutError = TEXT("not a creature breath table");
		return false;
	}
	auto Fail = [this, &OutError](const FString& Error)
	{
		Looks.Reset();
		Scripts.Reset();
		OutError = Error;
		return false;
	};
	for (int32 LookIndex = 0; LookIndex < LookValues->Num(); ++LookIndex)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		const TSharedPtr<FJsonObject>* ScriptValues = nullptr;
		FAcCreatureBreathLook Look;
		FString TintText;
		double Duration = 0.0;
		if (!(*LookValues)[LookIndex]->TryGetObject(Object) || !(*Object)->TryGetStringField(TEXT("name"), Look.Name) ||
			!AcSpellTableParsing::IsLookName(Look.Name) ||
			!(*Object)->TryGetStringField(TEXT("system"), Look.SystemPath) ||
			!Look.SystemPath.StartsWith(TEXT("/Game/")) ||
			!(*Object)->TryGetStringField(TEXT("tint"), TintText) || !AcSpellTableParsing::ReadTint(TintText, Look.Tint) ||
			!(*Object)->TryGetNumberField(TEXT("duration_s"), Duration) || !(Duration >= 0.5 && Duration <= 6.0) ||
			!(*Object)->TryGetObjectField(TEXT("scripts"), ScriptValues) || (*ScriptValues)->Values.IsEmpty())
		{
			return Fail(FString::Printf(TEXT("look %d needs a lower-case name, a /Game system, a \"#RRGGBB\" tint, "
				"duration_s (0.5-6) and one or more scripts"), LookIndex));
		}
		Look.DurationSeconds = static_cast<float>(Duration);
		if (Looks.ContainsByPredicate([&Look](const FAcCreatureBreathLook& Other) { return Other.Name == Look.Name; }))
		{
			return Fail(FString::Printf(TEXT("look %d repeats the name %s"), LookIndex, *Look.Name));
		}
		const int32 AssignedLook = Looks.Num();
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*ScriptValues)->Values)
		{
			uint32 ScriptId = 0;
			const TSharedPtr<FJsonObject>* ScriptObj = nullptr;
			FString MouthText;
			uint32 MouthEmitterId = 0;
			const TArray<TSharedPtr<FJsonValue>>* DirValues = nullptr;
			FVector LocalDir = FVector::ZeroVector;
			double Scale = 0.0;
			double RangeCm = 0.0;
			if (!AcSpellTableParsing::ReadHex(Entry.Key, ScriptId) || (ScriptId >> 24) != 0x33 ||
				!Entry.Value->TryGetObject(ScriptObj) ||
				!(*ScriptObj)->TryGetStringField(TEXT("mouth_emitter"), MouthText) ||
				!AcSpellTableParsing::ReadHex(MouthText, MouthEmitterId) || (MouthEmitterId >> 24) != 0x32 ||
				!(*ScriptObj)->TryGetArrayField(TEXT("direction"), DirValues) ||
				!AcReadBreathDirection(DirValues, LocalDir) ||
				!(*ScriptObj)->TryGetNumberField(TEXT("scale"), Scale) || !(Scale >= 0.25 && Scale <= 4.0) ||
				!(*ScriptObj)->TryGetNumberField(TEXT("range_cm"), RangeCm) || !(RangeCm >= 50.0 && RangeCm <= 800.0))
			{
				return Fail(FString::Printf(TEXT("look %s: script %s needs a 0x33 id, 0x32 mouth_emitter, non-zero "
					"3-vector direction, scale (0.25-4) and range_cm (50-800)"), *Look.Name, *Entry.Key));
			}
			if (Scripts.Contains(ScriptId))
			{
				return Fail(FString::Printf(TEXT("look %s: script %s is already claimed"), *Look.Name, *Entry.Key));
			}
			FAcCreatureBreathClaim Claim;
			Claim.Look = AssignedLook;
			Claim.MouthEmitterInfoId = MouthEmitterId;
			Claim.LocalDirectionAc = LocalDir;
			if ((*ScriptObj)->HasField(TEXT("mouth_offset")))
			{
				const TArray<TSharedPtr<FJsonValue>>* OffsetValues = nullptr;
				if (!(*ScriptObj)->TryGetArrayField(TEXT("mouth_offset"), OffsetValues) ||
					!AcReadBreathOffset(OffsetValues, Claim.MouthOffsetAc))
				{
					return Fail(FString::Printf(TEXT("look %s: script %s mouth_offset needs a 3-vector within +/-5 m"),
						*Look.Name, *Entry.Key));
				}
				Claim.bHasMouthOffset = true;
			}
			Claim.Scale = static_cast<float>(Scale);
			Claim.RangeCm = static_cast<float>(RangeCm);
			Scripts.Add(ScriptId, Claim);
		}
		Looks.Add(MoveTemp(Look));
	}
	return true;
}

FAcCreatureBreathClaim FAcCreatureBreathTable::Classify(uint32 ScriptId) const
{
	if (ScriptId == 0)
	{
		return FAcCreatureBreathClaim{};
	}
	const FAcCreatureBreathClaim* Claim = Scripts.Find(ScriptId);
	return Claim ? *Claim : FAcCreatureBreathClaim{};
}

const FAcCreatureBreathLook* FAcCreatureBreathTable::GetLook(int32 Look) const
{
	return Looks.IsValidIndex(Look) ? &Looks[Look] : nullptr;
}

FString FAcCreatureBreathTable::ShippedPath()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AcBridge"));
	return Plugin ? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"), TEXT("Effects"),
		TEXT("creature_breaths_v1.json")) : FString{};
}

static bool AcLoadShippedCreatureBreaths(FAcCreatureBreathTable& OutTable, FString& OutError)
{
	FString Json;
	const FString Path = FAcCreatureBreathTable::ShippedPath();
	if (Path.IsEmpty() || !FFileHelper::LoadFileToString(Json, *Path))
	{
		OutError = TEXT("missing creature_breaths_v1.json");
		return false;
	}
	return OutTable.LoadFromString(Json, OutError);
}

static FAcCreatureBreathTable& AcShippedCreatureBreaths()
{
	static FAcCreatureBreathTable Table = []
	{
		FAcCreatureBreathTable Loaded;
		FString Error;
		if (!AcLoadShippedCreatureBreaths(Loaded, Error))
		{
			UE_LOG(LogAcBridge, Error, TEXT("Creature breath table unavailable: %s"), *Error);
			Loaded = FAcCreatureBreathTable();
		}
		return Loaded;
	}();
	return Table;
}

const FAcCreatureBreathTable& FAcCreatureBreathTable::Shipped()
{
	return AcShippedCreatureBreaths();
}

bool FAcCreatureBreathTable::ReloadShipped(FString& OutError)
{
	FAcCreatureBreathTable Loaded;
	if (!AcLoadShippedCreatureBreaths(Loaded, OutError))
	{
		return false;
	}
	AcShippedCreatureBreaths() = MoveTemp(Loaded);
	return true;
}
