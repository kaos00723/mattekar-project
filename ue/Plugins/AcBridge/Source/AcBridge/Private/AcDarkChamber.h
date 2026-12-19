#pragma once

#include "Containers/Map.h"
#include "Containers/Array.h"
#include "Math/Transform.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

struct FAcEnvCell;
struct FProcMeshSection;
namespace AcDungeonGeneration { struct FBlockSnapshot; }

namespace AcDarkChamber
{
inline constexpr uint32 FloorSurface = 0x0800017Au;
inline constexpr uint32 OchreFloor = 0x08000246u;
inline constexpr uint32 OchreWall = 0x08000249u;
inline constexpr uint32 OchreUpperWall = 0x0800024Au;
inline constexpr uint32 OchreRoof = 0x08000251u;

// A wall or walkable ledge in the common frame of a multi-level hall.
struct FPanel
{
	FVector Base = FVector::ZeroVector;
	FVector Normal = FVector::ZeroVector;
	double Height = 0.;
	bool bDoor = false;
	double HalfWidth = 500. / 3.;
	double DoorHeight = 300.;
};

// A shared vertical turn. The signed slope distinguishes an exposed
// nose of rock from the inside of a bend.
struct FWallCorner
{
	FVector Foot = FVector::ZeroVector;
	FVector Bisector = FVector::ZeroVector;
	double Slope = 0.;
	double Top = 0.;
};

enum class EGallery : uint8 { None, Tiered, Low, Shaft, OchreMine, DarkMine };

struct FTile
{
	FTransform Frame = FTransform::Identity;
	uint8 OpenSides = 0;
	bool bTallOctagon = false;
	bool bDroppedCenter = false;
	EGallery Gallery = EGallery::None;
	TArray<FPanel> Panels;
	TArray<FWallCorner> Corners;
	TArray<FVector> Exits;

	bool IsGallery() const { return Gallery != EGallery::None; }
	bool IsMine() const { return Gallery == EGallery::OchreMine || Gallery == EGallery::DarkMine; }
	bool IsOchre() const { return bDroppedCenter || (IsGallery() && Gallery != EGallery::DarkMine); }
	double RoofHeight() const
	{
		if (Gallery == EGallery::Shaft) { return 1800.; }
		if (Gallery == EGallery::Tiered) { return 1600.; }
		return bTallOctagon || bDroppedCenter ? 1000. : 600.;
	}
};

struct FMineRun;

/** One immutable landblock's light survey. A mine can span hundreds of bays. */
class FMineSurvey
{
public:
	const FMineRun* FindRun(uint16 Floor, TFunctionRef<const FAcEnvCell*(uint32)> FindCell);

private:
	TMap<uint16, TSharedPtr<const FMineRun>> RunsByFloor;
};

void FindWallCorners(FTile& Tile, TConstArrayView<FPanel> Panels);
bool IsGallerySeed(const FAcEnvCell& Cell);
bool IsLowEntrance(const FAcEnvCell& Cell);
bool IsMineSeed(const FAcEnvCell& Cell);
void MeasureMine(uint32 Seed, TFunctionRef<const FAcEnvCell*(uint32)> FindCell, TMap<uint32, FTile>& OutTiles);
bool FindMineSeat(const FAcEnvCell& Cell, TFunctionRef<const FAcEnvCell*(uint16)> FindCell,
	FTile& OutTile, FVector& OutPoint, FVector& OutStrike, bool& bOutCeiling, TArray<uint16>& OutMembers,
	FMineSurvey* Survey);
void MeasureGallery(uint32 Seed, TFunctionRef<const FAcEnvCell*(uint32)> FindCell, TMap<uint32, FTile>& OutTiles);
bool IsCenter(const FAcEnvCell& Cell);
void Measure(const AcDungeonGeneration::FBlockSnapshot& Block, uint32 CenterId, TMap<uint32, FTile>& OutTiles);
/** Fit a wall or ceiling seam and return the cells sharing its lighting. */
bool FindPocket(const FAcEnvCell& Cell, TFunctionRef<const FAcEnvCell*(uint16)> FindCell,
	FTransform& OutMount, bool& bOutCeiling, TArray<uint16>& OutMembers, FMineSurvey* Survey = nullptr);
TArray<FProcMeshSection> Build(const FAcEnvCell& Cell, const FTile& Tile, TConstArrayView<FTransform> Openings = {});
}
