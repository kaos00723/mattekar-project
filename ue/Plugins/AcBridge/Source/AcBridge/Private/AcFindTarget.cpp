#include "AcFindTarget.h"

#include "AcLayoutProfileStore.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

static constexpr int32 GAcFindTargetDocumentVersion = 1;
/** The saved names of ENearbyOrder, in its order. */
static const TCHAR* const GAcNearbyOrderNames[] = {TEXT("default"), TEXT("distance"), TEXT("name"), TEXT("relevance")};

int32 AcFindTarget::ClampDetectionRange(const int32 Meters)
{
	const int32 Stepped = FMath::RoundToInt32(static_cast<float>(Meters) / DetectionRangeStep) * DetectionRangeStep;
	return FMath::Clamp(Stepped, MinDetectionRange, MaxDetectionRange);
}

int32 AcFindTarget::ClampAlertVolume(const int32 Percent)
{
	const int32 Stepped = FMath::RoundToInt32(static_cast<float>(Percent) / AlertVolumeStep) * AlertVolumeStep;
	return FMath::Clamp(Stepped, 0, MaxAlertVolume);
}

FString AcFindTarget::FormatPercent(const int32 Percent)
{
	return FString::Printf(TEXT("%d%%"), Percent);
}

FVector AcFindTarget::PlaceWorldMark(const bool bHasBounds, const FVector& BoundsMin, const FVector& BoundsMax,
	const FVector& Position)
{
	if (!bHasBounds)
	{
		return Position + FVector(0.0, 0.0, WorldMarkUnknownLiftCm);
	}
	const double Body = FMath::Max(BoundsMax.Z - BoundsMin.Z, WorldMarkMinBodyCm);
	return FVector((BoundsMin.X + BoundsMax.X) * 0.5, (BoundsMin.Y + BoundsMax.Y) * 0.5,
		BoundsMin.Z + Body + WorldMarkLiftCm);
}

FString AcFindTarget::FormatDistance(const double Meters)
{
	return FString::Printf(TEXT("%d m"), FMath::Max(0, FMath::FloorToInt32(Meters)));
}

bool AcFindTarget::Matches(const FWatchName& Watch, const FString& ObjectName)
{
	if (!Watch.bEnabled)
	{
		return false;
	}
	const FString Text = Watch.Text.TrimStartAndEnd();
	if (Text.IsEmpty())
	{
		return false;
	}
	const FString Name = ObjectName.TrimStartAndEnd();
	return Watch.bExact ? Name.Equals(Text, ESearchCase::IgnoreCase) : Name.Contains(Text, ESearchCase::IgnoreCase);
}

AcFindTarget::EAddResult AcFindTarget::CanAdd(const TConstArrayView<FWatchName> List, const FString& Text,
	const bool bExact)
{
	const FString Trimmed = Text.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return EAddResult::Empty;
	}
	if (Trimmed.Len() > MaxNameLength)
	{
		return EAddResult::TooLong;
	}
	for (const FWatchName& Existing : List)
	{
		// The same text may be in once as Exact and once as Contains.
		if (Existing.bExact == bExact && Existing.Text.Equals(Trimmed, ESearchCase::IgnoreCase))
		{
			return EAddResult::Duplicate;
		}
	}
	return List.Num() >= MaxWatchNames ? EAddResult::Full : EAddResult::Added;
}

AcFindTarget::EAddResult AcFindTarget::Add(TArray<FWatchName>& List, const FString& Text, const bool bExact)
{
	const EAddResult Result = CanAdd(List, Text, bExact);
	if (Result == EAddResult::Added)
	{
		FWatchName& Name = List.AddDefaulted_GetRef();
		Name.Text = Text.TrimStartAndEnd();
		Name.bExact = bExact;
		Name.bEnabled = true;
	}
	return Result;
}

FString AcFindTarget::Encode(const TConstArrayView<FWatchName> List, const FOptions& Options)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), GAcFindTargetDocumentVersion);
	const TSharedRef<FJsonObject> OptionsObject = MakeShared<FJsonObject>();
	OptionsObject->SetBoolField(TEXT("watch"), Options.bWatch);
	OptionsObject->SetNumberField(TEXT("range"), ClampDetectionRange(Options.DetectionRange));
	OptionsObject->SetBoolField(TEXT("chat"), Options.bChatAlert);
	OptionsObject->SetStringField(TEXT("order"), GAcNearbyOrderNames[static_cast<int32>(Options.NearbyOrder)]);
	OptionsObject->SetBoolField(TEXT("expand_all"), Options.bExpandAll);
	OptionsObject->SetBoolField(TEXT("players"), Options.bShowPlayers);
	OptionsObject->SetBoolField(TEXT("monsters"), Options.bShowMonsters);
	OptionsObject->SetBoolField(TEXT("other"), Options.bShowOther);
	OptionsObject->SetBoolField(TEXT("world_marks"), Options.bMarkInWorld);
	OptionsObject->SetBoolField(TEXT("sound_alert"), Options.bSoundAlert);
	OptionsObject->SetNumberField(TEXT("volume"), ClampAlertVolume(Options.AlertVolume));
	if (!Options.SoundName.IsEmpty())
	{
		OptionsObject->SetStringField(TEXT("sound"), Options.SoundName);
	}
	if (AcLayoutProfileFormat::IsValidChatTabId(Options.ChatTabId))
	{
		OptionsObject->SetStringField(TEXT("chat_tab"), Options.ChatTabId);
	}
	Root->SetObjectField(TEXT("options"), OptionsObject);
	TArray<TSharedPtr<FJsonValue>> Names;
	for (const FWatchName& Name : List)
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("text"), Name.Text);
		Entry->SetBoolField(TEXT("exact"), Name.bExact);
		Entry->SetBoolField(TEXT("on"), Name.bEnabled);
		Names.Add(MakeShared<FJsonValueObject>(Entry));
	}
	Root->SetArrayField(TEXT("names"), Names);
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Root, Writer);
	return Text;
}

bool AcFindTarget::Decode(const FString& Text, TArray<FWatchName>& OutList, FOptions& OutOptions)
{
	OutList.Reset();
	OutOptions = FOptions();
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}
	double Version = 0.0;
	if (!Root->TryGetNumberField(TEXT("version"), Version) ||
		Version != static_cast<double>(GAcFindTargetDocumentVersion))
	{
		return false;
	}
	if (const TSharedPtr<FJsonObject>* OptionsObject = nullptr; Root->TryGetObjectField(TEXT("options"), OptionsObject))
	{
		(*OptionsObject)->TryGetBoolField(TEXT("watch"), OutOptions.bWatch);
		(*OptionsObject)->TryGetBoolField(TEXT("chat"), OutOptions.bChatAlert);
		(*OptionsObject)->TryGetBoolField(TEXT("expand_all"), OutOptions.bExpandAll);
		(*OptionsObject)->TryGetBoolField(TEXT("players"), OutOptions.bShowPlayers);
		(*OptionsObject)->TryGetBoolField(TEXT("monsters"), OutOptions.bShowMonsters);
		(*OptionsObject)->TryGetBoolField(TEXT("other"), OutOptions.bShowOther);
		(*OptionsObject)->TryGetBoolField(TEXT("world_marks"), OutOptions.bMarkInWorld);
		(*OptionsObject)->TryGetBoolField(TEXT("sound_alert"), OutOptions.bSoundAlert);
		double Volume = 0.0;
		if ((*OptionsObject)->TryGetNumberField(TEXT("volume"), Volume) && FMath::IsFinite(Volume))
		{
			OutOptions.AlertVolume = ClampAlertVolume(FMath::RoundToInt32(FMath::Clamp(Volume, 0.0, 1000.0)));
		}
		FString Sound;
		if ((*OptionsObject)->TryGetStringField(TEXT("sound"), Sound))
		{
			// Only a name to show: the sound itself is the client's own copy beside the list.
			OutOptions.SoundName = Sound.TrimStartAndEnd().Left(MaxSoundNameLength);
		}
		// #8790: a tab id that is not one is Main Chat. A valid id the profile no longer has is kept: the alert falls
		// back to Main Chat while that tab is gone.
		if (FString ChatTab; (*OptionsObject)->TryGetStringField(TEXT("chat_tab"), ChatTab) &&
			AcLayoutProfileFormat::IsValidChatTabId(ChatTab))
		{
			OutOptions.ChatTabId = ChatTab;
		}
		FString Order;
		if ((*OptionsObject)->TryGetStringField(TEXT("order"), Order))
		{
			// An order this version does not know keeps the default.
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(GAcNearbyOrderNames); ++Index)
			{
				if (Order == GAcNearbyOrderNames[Index])
				{
					OutOptions.NearbyOrder = static_cast<ENearbyOrder>(Index);
				}
			}
		}
		double Range = MaxDetectionRange;
		if ((*OptionsObject)->TryGetNumberField(TEXT("range"), Range) && FMath::IsFinite(Range))
		{
			OutOptions.DetectionRange = ClampDetectionRange(FMath::RoundToInt32(FMath::Clamp(Range, 0.0, 1000.0)));
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
	if (Root->TryGetArrayField(TEXT("names"), Names))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Names)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			FString NameText;
			if (!Value.IsValid() || !Value->TryGetObject(Entry) || !(*Entry)->TryGetStringField(TEXT("text"), NameText))
			{
				continue;
			}
			bool bExact = false;
			bool bEnabled = true;
			(*Entry)->TryGetBoolField(TEXT("exact"), bExact);
			(*Entry)->TryGetBoolField(TEXT("on"), bEnabled);
			// A name the window would refuse (empty, too long, a duplicate, past 128) is dropped.
			if (Add(OutList, NameText, bExact) == EAddResult::Added)
			{
				OutList.Last().bEnabled = bEnabled;
			}
		}
	}
	return true;
}

FString AcFindTarget::FormatAlert(const TConstArrayView<FTarget> NewTargets)
{
	if (NewTargets.IsEmpty())
	{
		return FString();
	}
	FString Line = TEXT("Target Detected: ");
	const int32 Shown = FMath::Min(NewTargets.Num(), AlertNamesShown);
	for (int32 Index = 0; Index < Shown; ++Index)
	{
		if (Index > 0)
		{
			Line += TEXT(", ");
		}
		Line += FString::Printf(TEXT("%s (%s)"), *NewTargets[Index].Name, *FormatDistance(NewTargets[Index].DistanceMeters));
	}
	if (NewTargets.Num() > Shown)
	{
		Line += FString::Printf(TEXT(", +%d More"), NewTargets.Num() - Shown);
	}
	return Line;
}

void AcFindTarget::FWatch::Look(const double Now, const TConstArrayView<FCandidate> Candidates,
	const TConstArrayView<FWatchName> List, const FOptions& Options, TArray<FTarget>& OutNew)
{
	OutNew.Reset();
	Targets.Reset();
	if (Options.bWatch)
	{
		const double Range = ClampDetectionRange(Options.DetectionRange);
		for (const FCandidate& Candidate : Candidates)
		{
			const double Distance = Candidate.Relative.Size();
			if (Candidate.ObjectIid == 0 || !FMath::IsFinite(Distance) || Distance > Range)
			{
				continue;
			}
			const bool bMatch = List.ContainsByPredicate([&Candidate](const FWatchName& Watch)
			{
				return Matches(Watch, Candidate.Name);
			});
			if (bMatch)
			{
				FTarget& Target = Targets.AddDefaulted_GetRef();
				Target.ObjectIid = Candidate.ObjectIid;
				Target.Name = Candidate.Name.TrimStartAndEnd();
				Target.DistanceMeters = Distance;
			}
		}
		Targets.StableSort([](const FTarget& A, const FTarget& B)
		{
			return A.DistanceMeters != B.DistanceMeters ? A.DistanceMeters < B.DistanceMeters : A.ObjectIid < B.ObjectIid;
		});
	}
	// Out of range, unmatched or with the watch off, a target's 30 seconds run out.
	for (auto It = Seen.CreateIterator(); It; ++It)
	{
		if (Now - It.Value().LastSeconds > NewnessSeconds)
		{
			It.RemoveCurrent();
		}
	}
	for (const FTarget& Target : Targets)
	{
		FSeen* Known = Seen.Find(Target.ObjectIid);
		if (!Known || Known->Name != Target.Name)
		{
			OutNew.Add(Target);
		}
		FSeen& Entry = Seen.FindOrAdd(Target.ObjectIid);
		Entry.Name = Target.Name;
		Entry.LastSeconds = Now;
	}
}

void AcFindTarget::FWatch::Reset()
{
	Targets.Reset();
	Seen.Reset();
}

void AcFindTarget::FAlertQueue::Push(const FString& Line)
{
	if (Line.IsEmpty())
	{
		return;
	}
	Lines.Add(Line);
	while (Lines.Num() > MaxQueuedAlerts)
	{
		Lines.RemoveAt(0);
	}
}

bool AcFindTarget::FAlertQueue::Pop(const double Now, FString& OutLine)
{
	if (Lines.IsEmpty() || Now - LastSentSeconds < AlertIntervalSeconds)
	{
		return false;
	}
	OutLine = Lines[0];
	Lines.RemoveAt(0);
	LastSentSeconds = Now;
	return true;
}
