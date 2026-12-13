#include "AcWorldArtCoverage.h"

#include "AcAssetLibrary.h"
#include "AcBridgeSubsystem.h"
#include "AcCharacterPresentationDomain.h"
#include "Containers/Map.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/Paths.h"
#include "Util/AcFrameMath.h"
#include "Util/AcManifest.h"

TArray<AcWorldArtCoverage::FNearestHit> AcWorldArtCoverage::FindNearestOriginal(const FVector2D& OriginMeters,
	int32 Count, TFunctionRef<bool(uint32 LandblockWord, TArray<FSceneryRecord>& OutRecords)> ReadBlock,
	TFunctionRef<ESetupArt(uint32 SetupId)> ClassifySetup)
{
	constexpr double LandblockMeters = 192.0;
	constexpr int32 LastAxis = 0xFE;
	// Far enough to reach every landblock even from a corner of the map.
	constexpr int32 LastRing = 2 * LastAxis + 1;
	TArray<FNearestHit> Result;
	if (Count <= 0)
	{
		return Result;
	}
	const int32 OriginX = FMath::FloorToInt32(OriginMeters.X / LandblockMeters);
	const int32 OriginY = FMath::FloorToInt32(OriginMeters.Y / LandblockMeters);
	TMap<uint32, ESetupArt> ArtBySetup;
	TMap<uint32, FNearestHit> NearestBySetup;
	TArray<FSceneryRecord> Records;
	auto Visit = [&](int32 X, int32 Y)
	{
		if (X < 0 || Y < 0 || X > LastAxis || Y > LastAxis)
		{
			return;
		}
		const uint32 Word = (static_cast<uint32>(X) << 8) | static_cast<uint32>(Y);
		Records.Reset();
		if (!ReadBlock(Word, Records))
		{
			return;
		}
		for (const FSceneryRecord& Record : Records)
		{
			const ESetupArt* Art = ArtBySetup.Find(Record.SetupId);
			if (!Art)
			{
				Art = &ArtBySetup.Add(Record.SetupId, ClassifySetup(Record.SetupId));
			}
			if (*Art != ESetupArt::Original)
			{
				continue;
			}
			const FVector2D Position(X * LandblockMeters + Record.LocalPosition.X,
				Y * LandblockMeters + Record.LocalPosition.Y);
			const double Distance = FVector2D::Distance(Position, OriginMeters);
			const FNearestHit* Nearest = NearestBySetup.Find(Record.SetupId);
			if (!Nearest || Distance < Nearest->DistanceMeters)
			{
				NearestBySetup.Add(Record.SetupId, FNearestHit{Record.SetupId, Word, Record.LocalPosition, Distance});
			}
		}
	};
	auto SortedHits = [&NearestBySetup]()
	{
		TArray<FNearestHit> Hits;
		NearestBySetup.GenerateValueArray(Hits);
		Hits.Sort([](const FNearestHit& Left, const FNearestHit& Right)
		{
			return Left.DistanceMeters != Right.DistanceMeters
				? Left.DistanceMeters < Right.DistanceMeters : Left.SetupId < Right.SetupId;
		});
		return Hits;
	};
	for (int32 Ring = 0; Ring <= LastRing; ++Ring)
	{
		if (Ring == 0)
		{
			Visit(OriginX, OriginY);
		}
		else
		{
			for (int32 Offset = -Ring; Offset <= Ring; ++Offset)
			{
				Visit(OriginX + Offset, OriginY - Ring);
				Visit(OriginX + Offset, OriginY + Ring);
			}
			for (int32 Offset = -Ring + 1; Offset < Ring; ++Offset)
			{
				Visit(OriginX - Ring, OriginY + Offset);
				Visit(OriginX + Ring, OriginY + Offset);
			}
		}
		// Every placement in the next ring is at least Ring landblocks from the origin.
		if (NearestBySetup.Num() >= Count)
		{
			Result = SortedHits();
			if (Result[Count - 1].DistanceMeters <= Ring * LandblockMeters)
			{
				Result.SetNum(Count);
				return Result;
			}
		}
	}
	Result = SortedHits();
	if (Result.Num() > Count)
	{
		Result.SetNum(Count);
	}
	return Result;
}

FString AcWorldArtCoverage::TeleportCommand(uint32 LandblockWord, const FVector& LocalPosition)
{
	constexpr double CellMeters = 24.0;
	const double X = FMath::Clamp(LocalPosition.X, 0.0, 191.999);
	const double Y = FMath::Clamp(LocalPosition.Y, 0.0, 191.999);
	const uint32 CellX = static_cast<uint32>(FMath::Clamp(FMath::FloorToInt32(X / CellMeters), 0, 7));
	const uint32 CellY = static_cast<uint32>(FMath::Clamp(FMath::FloorToInt32(Y / CellMeters), 0, 7));
	const uint32 Cell = ((LandblockWord & 0xFFFFu) << 16) | (1u + CellX * 8u + CellY);
	return FString::Printf(TEXT("@teleloc 0x%08X [%.3f %.3f %.3f] 1 0 0 0"), Cell, X, Y, LocalPosition.Z + 1.0);
}

FString AcWorldArtCoverage::MapCoordinates(uint32 LandblockWord, const FVector& LocalPosition)
{
	const double WorldX = static_cast<double>((LandblockWord >> 8) & 0xFF) * 192.0 + LocalPosition.X;
	const double WorldY = static_cast<double>(LandblockWord & 0xFF) * 192.0 + LocalPosition.Y;
	const double EastWest = WorldX / 240.0 - 101.95;
	const double NorthSouth = WorldY / 240.0 - 101.95;
	return FString::Printf(TEXT("%.1f%s %.1f%s"), FMath::Abs(NorthSouth), NorthSouth < 0.0 ? TEXT("S") : TEXT("N"),
		FMath::Abs(EastWest), EastWest < 0.0 ? TEXT("W") : TEXT("E"));
}

#if WITH_EDITOR

namespace
{
	// Reads landblock_scenery.bin (datpipe PlacementBin.cs, ACPL v1/v2) on its own handle, so the search never
	// touches the streamer's in-window placement cache.
	class FSceneryBinReader
	{
	public:
		bool Open(const FString& InPath, FString& OutError)
		{
			Path = InPath;
			IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
			FileSize = PlatformFile.FileSize(*Path);
			Stamp = PlatformFile.GetTimeStamp(*Path);
			File.Reset(PlatformFile.OpenRead(*Path));
			uint8 Header[12] = {};
			if (!File || FileSize < 12 || !File->Read(Header, 12) || FMemory::Memcmp(Header, "ACPL", 4) != 0)
			{
				OutError = FString::Printf(TEXT("%s is missing or not a scenery placement bin"), *Path);
				return false;
			}
			uint32 Version = 0;
			uint32 BlockCount = 0;
			FMemory::Memcpy(&Version, Header + 4, 4);
			FMemory::Memcpy(&BlockCount, Header + 8, 4);
			RecordBytes = Version == 2 ? 40 : (Version == 1 ? 36 : 0);
			constexpr uint32 EntryBytes = 2 + 4 + 8;
			TArray<uint8> Entries;
			Entries.SetNumUninitialized(static_cast<int32>(BlockCount * EntryBytes));
			if (RecordBytes == 0 || 12 + static_cast<int64>(Entries.Num()) > FileSize ||
				(BlockCount > 0 && !File->Read(Entries.GetData(), Entries.Num())))
			{
				OutError = FString::Printf(TEXT("%s: unsupported version %u or truncated table"), *Path, Version);
				return false;
			}
			for (uint32 Index = 0; Index < BlockCount; ++Index)
			{
				const uint8* Entry = Entries.GetData() + Index * EntryBytes;
				uint16 Word = 0;
				uint32 Count = 0;
				int64 Offset = 0;
				FMemory::Memcpy(&Word, Entry, 2);
				FMemory::Memcpy(&Count, Entry + 2, 4);
				FMemory::Memcpy(&Offset, Entry + 6, 8);
				if (Offset >= 0 && Offset + static_cast<int64>(Count) * RecordBytes <= FileSize)
				{
					Blocks.Add(Word, FBlock{Offset, Count});
				}
			}
			return true;
		}

		bool ReadBlock(uint32 Word, TArray<AcWorldArtCoverage::FSceneryRecord>& OutRecords)
		{
			const FBlock* Block = Blocks.Find(Word);
			if (!Block || Block->Count == 0)
			{
				return false;
			}
			Bytes.SetNumUninitialized(static_cast<int32>(Block->Count * RecordBytes));
			if (!File->Seek(Block->Offset) || !File->Read(Bytes.GetData(), Bytes.Num()))
			{
				return false;
			}
			// v2 records lead with the placement id; both then carry the Setup and the landblock-local position.
			const uint32 SetupOffset = RecordBytes == 40 ? 4 : 0;
			OutRecords.Reserve(OutRecords.Num() + static_cast<int32>(Block->Count));
			for (uint32 Index = 0; Index < Block->Count; ++Index)
			{
				const uint8* Record = Bytes.GetData() + Index * RecordBytes + SetupOffset;
				AcWorldArtCoverage::FSceneryRecord& Out = OutRecords.AddDefaulted_GetRef();
				float Position[3] = {};
				FMemory::Memcpy(&Out.SetupId, Record, 4);
				FMemory::Memcpy(Position, Record + 4, 12);
				Out.LocalPosition = FVector(Position[0], Position[1], Position[2]);
			}
			return true;
		}

		TArray<uint32> BlockWords() const
		{
			TArray<uint32> Words;
			Blocks.GetKeys(Words);
			return Words;
		}

		FString CacheKey() const
		{
			return FString::Printf(TEXT("%s|%lld|%s"), *Path, FileSize, *Stamp.ToString());
		}

	private:
		struct FBlock
		{
			int64 Offset = 0;
			uint32 Count = 0;
		};
		FString Path;
		int64 FileSize = 0;
		FDateTime Stamp;
		TUniquePtr<IFileHandle> File;
		uint32 RecordBytes = 0;
		TMap<uint32, FBlock> Blocks;
		TArray<uint8> Bytes;
	};
}

/** How often each Setup is placed across the whole world, read once per scenery bin. */
static const TMap<uint32, int32>& WorldPlacementCounts(FSceneryBinReader& Reader)
{
	static FString CountedKey;
	static TMap<uint32, int32> Counts;
	if (CountedKey != Reader.CacheKey())
	{
		Counts.Reset();
		TArray<AcWorldArtCoverage::FSceneryRecord> Records;
		for (const uint32 Word : Reader.BlockWords())
		{
			Records.Reset();
			if (Reader.ReadBlock(Word, Records))
			{
				for (const AcWorldArtCoverage::FSceneryRecord& Record : Records)
				{
					++Counts.FindOrAdd(Record.SetupId);
				}
			}
		}
		CountedKey = Reader.CacheKey();
	}
	return Counts;
}

/** Setups the reviewer has ruled on: one hex id per line, the rest of the line (and # comments) ignored. */
static TSet<uint32> LoadSkippedSetups(const FString& Path)
{
	TSet<uint32> Skipped;
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *Path);
	for (const FString& Line : Lines)
	{
		TArray<FString> Tokens;
		Line.ParseIntoArrayWS(Tokens);
		if (Tokens.IsEmpty() || Tokens[0].StartsWith(TEXT("#")))
		{
			continue;
		}
		FString Hex = Tokens[0];
		Hex.RemoveFromStart(TEXT("0x"), ESearchCase::IgnoreCase);
		if (const uint32 SetupId = static_cast<uint32>(FCString::Strtoui64(*Hex, nullptr, 16)))
		{
			Skipped.Add(SetupId);
		}
	}
	return Skipped;
}

static void RunNearestUnremastered(const TArray<FString>& Arguments, UWorld* World, FOutputDevice& Output)
{
	using namespace AcWorldArtCoverage;
	int32 Count = 5;
	bool bTeleport = false;
	for (const FString& Argument : Arguments)
	{
		if (Argument.Equals(TEXT("go"), ESearchCase::IgnoreCase))
		{
			bTeleport = true;
		}
		else if (Argument.IsNumeric())
		{
			Count = FMath::Clamp(FCString::Atoi(*Argument), 1, 50);
		}
	}
	UAcBridgeSubsystem* Bridge = World ? World->GetSubsystem<UAcBridgeSubsystem>() : nullptr;
	UAcAssetLibrary* Assets = Bridge ? Bridge->GetDomain<UAcAssetLibrary>() : nullptr;
	APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	if (!Assets || !Controller)
	{
		Output.Log(ELogVerbosity::Error, TEXT("AC_WORLDART_UNREMASTERED refused: start PIE and enter the world"));
		return;
	}
	FSceneryBinReader Reader;
	FString Error;
	if (!Reader.Open(AcUtil::AcLooseArtifactPath(TEXT("landblock_scenery.bin")), Error))
	{
		Output.Logf(ELogVerbosity::Error, TEXT("AC_WORLDART_UNREMASTERED refused: %s"), *Error);
		return;
	}
	const UAcCharacterPresentationDomain* Characters = Bridge->GetDomain<UAcCharacterPresentationDomain>();
	const FString SkipPath = FPaths::ConvertRelativePathToFull(
		FPaths::ProjectSavedDir() / TEXT("WorldArtReview") / TEXT("skipped_setups.txt"));
	const TSet<uint32> Skipped = LoadSkippedSetups(SkipPath);
	int32 RemasteredSetups = 0;
	int32 SkippedSetups = 0;
	auto Classify = [&](uint32 SetupId)
	{
		ESetupArt Art = ESetupArt::Original;
		if (Skipped.Contains(SetupId) || Assets->IsSetupMeshEmptyByDesign(SetupId) ||
			(Characters && Characters->HasRuntimeDefaultAnimation(SetupId)))
		{
			Art = ESetupArt::Skip;
			++SkippedSetups;
		}
		else if (Assets->PlansRemasteredSetupMesh(SetupId))
		{
			Art = ESetupArt::Remastered;
			++RemasteredSetups;
		}
		return Art;
	};

	// The camera, not the character, so a reviewer flying the free camera searches from where they look.
	FVector ViewLocation{FVector::ZeroVector};
	FRotator ViewRotation{FRotator::ZeroRotator};
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Absolute = ViewLocation + FVector(World->OriginLocation);
	const FVector2D Origin(Absolute.X / AcUtil::AcToUe, -Absolute.Y / AcUtil::AcToUe);
	const TArray<FNearestHit> Hits = FindNearestOriginal(Origin, Count,
		[&Reader](uint32 Word, TArray<FSceneryRecord>& OutRecords) { return Reader.ReadBlock(Word, OutRecords); },
		Classify);
	const TMap<uint32, int32>& WorldCounts = WorldPlacementCounts(Reader);

	Output.Logf(TEXT("AC_WORLDART_UNREMASTERED_SEARCH hits=%d remastered_setups=%d skipped_setups=%d skip_file=%s"),
		Hits.Num(), RemasteredSetups, SkippedSetups, *SkipPath);
	for (const FNearestHit& Hit : Hits)
	{
		const FVector AcWorld(((Hit.LandblockWord >> 8) & 0xFF) * AcUtil::AcLandblockMeters + Hit.LocalPosition.X,
			(Hit.LandblockWord & 0xFF) * AcUtil::AcLandblockMeters + Hit.LocalPosition.Y, Hit.LocalPosition.Z);
		const FVector AbsoluteCm = AcUtil::AcWorldToUe(AcWorld, FIntVector::ZeroValue);
		Output.Logf(TEXT("AC_WORLDART_UNREMASTERED {\"setup\":\"0x%08X\",\"distance_m\":%.0f,\"world_placements\":%d,")
			TEXT("\"map\":\"%s\",\"teleport\":\"%s\",\"absolute_cm\":[%.0f,%.0f,%.0f]}"),
			Hit.SetupId, Hit.DistanceMeters, WorldCounts.FindRef(Hit.SetupId),
			*MapCoordinates(Hit.LandblockWord, Hit.LocalPosition),
			*TeleportCommand(Hit.LandblockWord, Hit.LocalPosition), AbsoluteCm.X, AbsoluteCm.Y, AbsoluteCm.Z);
	}
	if (bTeleport && !Hits.IsEmpty() && GEngine)
	{
		const FString Say = TEXT("ac.Native.Say ") + TeleportCommand(Hits[0].LandblockWord, Hits[0].LocalPosition);
		GEngine->Exec(World, *Say, Output);
	}
}

static FAutoConsoleCommandWithWorldArgsAndOutputDevice GNearestUnremastered(
	TEXT("ac.WorldArt.NearestUnremastered"),
	TEXT("List the scenery nearest the camera that still draws its original art, one per Setup, searching the whole ")
	TEXT("world: ac.WorldArt.NearestUnremastered [count=5] [go]. 'go' teleports to the first. Setups listed in ")
	TEXT("Saved/WorldArtReview/skipped_setups.txt are left out (the world-art-review skill)."),
	FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateStatic(&RunNearestUnremastered));
#endif
