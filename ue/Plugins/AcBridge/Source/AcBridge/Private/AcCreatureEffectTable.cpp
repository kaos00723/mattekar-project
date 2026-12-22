#include "AcCreatureEffectTable.h"

#include "AcBridgeLog.h"
#include "AcSpellTableParsing.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

static constexpr const TCHAR* AcCreatureEffectSchema = TEXT("mattekar.creature-effects.v1");

bool FAcCreatureEffectTable::LoadFromString(const FString& Json, FString& OutError)
{
	Looks.Reset();
	Claims.Reset();
	UnscopedClaimedSetups.Reset();
	PilotClaimedSetups.Reset();
	PilotScopedSetups.Reset();
	TSharedPtr<FJsonObject> Root;
	FString Schema;
	const TArray<TSharedPtr<FJsonValue>>* LookValues = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() ||
		!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != AcCreatureEffectSchema ||
		!Root->TryGetArrayField(TEXT("looks"), LookValues))
	{
		OutError = TEXT("not a creature effect table");
		return false;
	}
	auto Fail = [this, &OutError](const FString& Error)
	{
		Looks.Reset();
		Claims.Reset();
		UnscopedClaimedSetups.Reset();
		PilotClaimedSetups.Reset();
		PilotScopedSetups.Reset();
		OutError = Error;
		return false;
	};
	for (int32 LookIndex = 0; LookIndex < LookValues->Num(); ++LookIndex)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		const TSharedPtr<FJsonObject>* SetupValues = nullptr;
		FAcCreatureEffectLook Look;
		FString TintText;
		double Height = 0.0;
		double Radius = 0.0;
		if (!(*LookValues)[LookIndex]->TryGetObject(Object) || !(*Object)->TryGetStringField(TEXT("name"), Look.Name) ||
			!AcSpellTableParsing::IsLookName(Look.Name) ||
			!(*Object)->TryGetStringField(TEXT("system"), Look.SystemPath) ||
			!(Look.IsHideOnly() || Look.SystemPath.StartsWith(TEXT("/Game/"))) ||
			!(*Object)->TryGetStringField(TEXT("tint"), TintText) || !AcSpellTableParsing::ReadTint(TintText, Look.Tint) ||
			!(*Object)->TryGetNumberField(TEXT("height_cm"), Height) || !(Height >= 30.0 && Height <= 1000.0) ||
			!(*Object)->TryGetNumberField(TEXT("radius_cm"), Radius) || !(Radius >= 10.0 && Radius <= 500.0) ||
			!(*Object)->TryGetObjectField(TEXT("setups"), SetupValues) || (*SetupValues)->Values.IsEmpty())
		{
			return Fail(FString::Printf(TEXT("look %d needs a lower-case name (letters and digits), a /Game system (or "
				"\"\" to hide only), a \"#RRGGBB\" tint, the creature's height_cm (30-1000) and radius_cm (10-500) and "
				"one or more setups"), LookIndex));
		}
		Look.HeightCm = static_cast<float>(Height);
		Look.RadiusCm = static_cast<float>(Radius);
		if ((*Object)->HasField(TEXT("pilot")))
		{
			if (!(*Object)->TryGetStringField(TEXT("pilot"), Look.PilotName) || Look.PilotName.IsEmpty())
			{
				return Fail(FString::Printf(TEXT("look %s: pilot must be a non-empty payload directory name"), *Look.Name));
			}
		}
		if (Looks.ContainsByPredicate([&Look](const FAcCreatureEffectLook& Other) { return Other.Name == Look.Name; }))
		{
			return Fail(FString::Printf(TEXT("look %d repeats the name %s"), LookIndex, *Look.Name));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Setup : (*SetupValues)->Values)
		{
			uint32 SetupId = 0;
			const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
			if (!AcSpellTableParsing::ReadHex(Setup.Key, SetupId) || (SetupId >> 24) != 0x02 ||
				!Setup.Value->TryGetArray(Emitters) || Emitters->IsEmpty())
			{
				return Fail(FString::Printf(TEXT("look %s: setup %s needs a 0x02 id and one or more emitters"),
					*Look.Name, *Setup.Key));
			}
			for (const TSharedPtr<FJsonValue>& Emitter : *Emitters)
			{
				FString Text;
				uint32 InfoId = 0;
				if (!Emitter->TryGetString(Text) || !AcSpellTableParsing::ReadHex(Text, InfoId) || (InfoId >> 24) != 0x32)
				{
					return Fail(FString::Printf(TEXT("look %s: setup %s lists an emitter that is not a 0x32 id"),
						*Look.Name, *Setup.Key));
				}
				const int32 CurrentLookIndex = Looks.Num();
				const uint64 Key = (static_cast<uint64>(SetupId) << 32) | InfoId;
				TArray<int32, TInlineAllocator<2>>& Existing = Claims.FindOrAdd(Key);
				for (const int32 OtherIndex : Existing)
				{
					if (OtherIndex == CurrentLookIndex || Looks[OtherIndex].PilotName == Look.PilotName)
					{
						return Fail(FString::Printf(TEXT("look %s: setup %s emitter %s is already claimed"), *Look.Name,
							*Setup.Key, *Text));
					}
				}
				Existing.Add(CurrentLookIndex);
				if (Look.PilotName.IsEmpty())
				{
					UnscopedClaimedSetups.Add(SetupId);
				}
				else
				{
					PilotClaimedSetups.FindOrAdd(SetupId).Add(Look.PilotName);
					PilotScopedSetups.Add(SetupId);
				}
			}
		}
		Looks.Add(MoveTemp(Look));
	}
	return true;
}

int32 FAcCreatureEffectTable::Classify(uint32 SetupId, uint32 EmitterInfoId, const FString& ActivePilotName) const
{
	const TArray<int32, TInlineAllocator<2>>* Candidates = Claims.Find((static_cast<uint64>(SetupId) << 32) | EmitterInfoId);
	if (!Candidates)
	{
		return INDEX_NONE;
	}
	int32 FallbackUnscoped = INDEX_NONE;
	for (const int32 LookIndex : *Candidates)
	{
		const FString& RequiredPilot = Looks[LookIndex].PilotName;
		if (RequiredPilot.IsEmpty())
		{
			FallbackUnscoped = LookIndex;
		}
		else if (!ActivePilotName.IsEmpty() && RequiredPilot == ActivePilotName)
		{
			return LookIndex;
		}
	}
	return FallbackUnscoped;
}

bool FAcCreatureEffectTable::ClaimsSetup(uint32 SetupId, const FString& ActivePilotName) const
{
	if (UnscopedClaimedSetups.Contains(SetupId))
	{
		return true;
	}
	if (!ActivePilotName.IsEmpty())
	{
		if (const TSet<FString>* Pilots = PilotClaimedSetups.Find(SetupId))
		{
			return Pilots->Contains(ActivePilotName);
		}
	}
	return false;
}

const FAcCreatureEffectLook* FAcCreatureEffectTable::GetLook(int32 Look) const
{
	return Looks.IsValidIndex(Look) ? &Looks[Look] : nullptr;
}

FString FAcCreatureEffectTable::ShippedPath()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AcBridge"));
	return Plugin ? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"), TEXT("Effects"),
		TEXT("creature_effects_v1.json")) : FString{};
}

static bool AcLoadShippedCreatureEffects(FAcCreatureEffectTable& OutTable, FString& OutError)
{
	FString Json;
	const FString Path = FAcCreatureEffectTable::ShippedPath();
	if (Path.IsEmpty() || !FFileHelper::LoadFileToString(Json, *Path))
	{
		OutError = TEXT("missing creature_effects_v1.json");
		return false;
	}
	return OutTable.LoadFromString(Json, OutError);
}

static FAcCreatureEffectTable& AcShippedCreatureEffects()
{
	static FAcCreatureEffectTable Table = []
	{
		FAcCreatureEffectTable Loaded;
		FString Error;
		if (!AcLoadShippedCreatureEffects(Loaded, Error))
		{
			// Every creature effect then keeps its retail emitters.
			UE_LOG(LogAcBridge, Error, TEXT("Creature effect table unavailable: %s"), *Error);
			Loaded = FAcCreatureEffectTable();
		}
		return Loaded;
	}();
	return Table;
}

const FAcCreatureEffectTable& FAcCreatureEffectTable::Shipped()
{
	return AcShippedCreatureEffects();
}

bool FAcCreatureEffectTable::ReloadShipped(FString& OutError)
{
	FAcCreatureEffectTable Loaded;
	if (!AcLoadShippedCreatureEffects(Loaded, OutError))
	{
		return false;
	}
	AcShippedCreatureEffects() = MoveTemp(Loaded);
	return true;
}
