#pragma once

#include "HAL/Platform.h"
#include "Math/Vector.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"

struct FAcEnvCell;
struct FAcScenePlacement;
class USceneComponent;

/**
 * Retail bare light markers (a setup with a light and nothing to draw) that a Remastered dressing owns (#4992).
 *
 * Bare markers are how retail lights its dungeons: about 75,000 of them stand in 71,000 dungeon cells, 67,000 of
 * which have no other light, and two thirds sit 3 cm above the floor. So Remastered never retires them by default.
 * A marker goes dark only where a dressing owns its light: the dressing relights the spot, or its geometry turns the
 * marker's light into an artifact (a floor-level light grazing a fitted bank, a hard disc on a fitted floor).
 *
 * A whole cell: an Olthoi whole-room remaster owns every unclaimed light in its cell,
 * decided live on its shell (AcOlthoiWholeRoom::OwnsLighting, #4225). A marker: this module, decided once when the
 * cell streams in. The streamer tags such a marker's holder (Tag); UAcSetupLightService keeps it dark while World Art
 * is Remastered, and Classic draws it as retail does. The prefab light rules and the Tomb kit do not count it as a
 * light that is already there. A passage quartz replacement is conditional on the live mount and shell.
 */
namespace AcRetiredMarkers
{
	/** On the holder of a bare marker a dressing owns. */
	inline const FName Tag(TEXT("MattekarRetiredDungeonMarker"));
	/** Fitted gallery deck with post lanterns or a central hoist. */
	inline const FName MineGalleryTag(TEXT("MattekarMineGallery"));

	inline constexpr uint32 GreenPassageMarker = 0x0200080E;
	inline constexpr uint32 GalleryMarker = 0x0200081E;
	inline constexpr uint32 WarmChamberMarker = 0x02000360;
	inline constexpr uint32 RedChamberMarker = 0x020007FB;
	inline constexpr uint32 LowGradeMarker = 0x0200027E;

	inline bool IsGradeMarker(uint32 SetupId)
	{
		return SetupId == 0x02000362 || SetupId == LowGradeMarker;
	}

	/** A low red marker supplies only faint bounce in a fitted dark chamber.
	 * Measure in the marker cell, even when the vein sits on the shell above. */
	inline bool IsRedChamberFill(uint32 SetupId, double LocalHeight)
	{
		// The pools sit 3-11 cm above the landings and down both banks
		// of the six-metre drop. Ramp origins are at the upper landing.
		return SetupId == RedChamberMarker && LocalHeight >= -600. && LocalHeight <= 12.;
	}

	/** The gallery owns its bare floor pool even when a server display displaces the hoist. */
	bool IsMineGalleryPool(const USceneComponent& Shell, uint32 SetupId, const FVector& MarkerLocation);

	/** A fitted EarthTunnel floor can keep a marker as diffuse fill. */
	bool IsDiffuseFill(const USceneComponent& Shell, uint32 SetupId, const FVector& MarkerLocation);

	/** Exclude the marker being replaced from the quartz decision, even before the mount exists. */
	bool CanReplaceWithQuartz(const USceneComponent& Shell, uint32 SetupId, const FVector& Local);

	/** Checked live so a missing, blocked or streamed-out mineral leaves the original pool intact. */
	bool IsCoveredByQuartz(const USceneComponent& Shell, uint32 SetupId, const FVector& MarkerLocation);

	/**
	 * Whether a dressing owns the light of this static placement standing in Cell (FullCellId), so it goes dark under
	 * Remastered World Art. FindCell returns another cell of the same landblock by index.
	 */
	bool IsOwned(const FAcEnvCell& Cell, uint32 FullCellId, const FAcScenePlacement& Placement,
		TFunctionRef<const FAcEnvCell*(uint16)> FindCell);
}
