#include "AcRetiredMarkers.h"

#include "AcDrudgeCitadel.h"
#include "AcWorldStreamerTypes.h"
#include "Components/PointLightComponent.h"

/** One bare marker placement a reviewed dressing owns, where no rule of its set names it. */
struct FAcOwnedMarker
{
	uint32 CellId = 0;
	uint32 PlacementId = 0;
	uint32 ModelId = 0;
};

static constexpr FAcOwnedMarker OwnedMarkers[] = {
	// The vein in the dropped centre takes over its bare floor pool.
	{0x018F025C, 0xC00000C1, AcRetiredMarkers::WarmChamberMarker},
	// The tall EarthTunnel octagon's centre and threshold pools kept the
	// wall and ceiling veins off across both storeys. Other warm markers stay.
	{0x003F014B, 0xC0000169, AcRetiredMarkers::WarmChamberMarker},
	{0x003F014C, 0xC000016A, AcRetiredMarkers::WarmChamberMarker},
	// Glenden Wood: two white floor markers whose hard discs lit the fitted masonry (#4335).
	{0x01E303C0, 0xC00001EB, 0x020001CA},
	{0x01E303BA, 0xC00001EA, 0x020001CA},
	// Mount Ingot's large chamber (#4992): four floor markers 3 cm up, with 7.8 m and 10.4 m of reach, lit the foot
	// of the earthen banks as a bright wedge with no fixture to explain it. The adjoining passage lights keep the
	// chamber lit; the EarthTunnel set's large-room lighting (#4973) is its own.
	{0x64480142, 0xC000000B, 0x02000364},
	{0x6448014F, 0xC000000C, 0x02000364},
	{0x64480143, 0xC0000050, 0x02000839},
	{0x64480151, 0xC0000051, 0x02000839},
	// Mount Ingot's quartz-lit three-way. The bare light just above the tread
	// reflects as a white disc from both approaches. Other turns use the same setup.
	{0x64480161, 0xC0000005, 0x02000363},
	// The two adjoining ochre crossings have a vault or bank pocket each.
	// Their floor markers instead cast golem shadows up onto the roof.
	{0x6448016A, 0xC0000007, 0x02000363},
	{0x6448016F, 0xC0000008, 0x02000363},
};

bool AcRetiredMarkers::IsMineGalleryPool(const USceneComponent& Shell, uint32 SetupId, const FVector& MarkerLocation)
{
	if (SetupId != WarmChamberMarker || !Shell.ComponentHasTag(MineGalleryTag)) { return false; }
	// The setup stands at the deck origin but its light sits about 3 cm above it.
	return FVector::DistSquared(Shell.GetComponentLocation(), MarkerLocation) <= FMath::Square(5.);
}

bool AcRetiredMarkers::IsDiffuseFill(const USceneComponent& Shell, uint32 SetupId, const FVector& MarkerLocation)
{
	const bool bRed = SetupId == RedChamberMarker;
	const bool bChamber = SetupId == WarmChamberMarker || bRed;
	const bool bFlatRoom = SetupId == 0x02000363;
	if (!bChamber && !bFlatRoom && SetupId != GreenPassageMarker) { return false; }
	const double Height = Shell.GetComponentTransform().InverseTransformPosition(MarkerLocation).Z;
	if (bRed)
	{
		if (!IsRedChamberFill(SetupId, Height)) { return false; }
	}
	else if (Height < 0. || Height > (bChamber || bFlatRoom ? 10. : 90.)) { return false; }
	const FName Finish = bFlatRoom ? TEXT("flat_room") : bChamber ? TEXT("dark_chamber") : TEXT("gray_narrow");
	for (const USceneComponent* Child : Shell.GetAttachChildren())
	{
		if (IsValid(Child) && Child->IsVisible() && Child->ComponentHasTag(TEXT("MattekarEarthTunnelJunction")) &&
			Child->ComponentHasTag(Finish))
		{
			return true;
		}
	}
	return false;
}

bool AcRetiredMarkers::CanReplaceWithQuartz(const USceneComponent& Shell, uint32 SetupId, const FVector& Local)
{
	const bool bGrade = IsGradeMarker(SetupId);
	const bool bGallery = SetupId == GalleryMarker;
	if (!bGrade && !bGallery && SetupId != 0x02000363) { return false; }
	// Only the bare pools at the centre of a fitted gallery course.
	if (bGallery && (Local.SizeSquared2D() > 100. || Local.Z > 10.)) { return false; }
	const double Height = Local.Z + (bGrade ? .6 * (Local.Y + 500.) : 0.);
	// The same warm marker also lights walls and vaults. Only replace its
	// floor placements, measured from the sloping tread in shell space.
	if (Height < 0. || Height > (SetupId == LowGradeMarker ? 20. : 90.)) { return false; }
	for (const USceneComponent* Child : Shell.GetAttachChildren())
	{
		if (!IsValid(Child) || !Child->IsVisible() || !Child->ComponentHasTag(TEXT("MattekarEarthTunnelJunction"))) { continue; }
		if (bGallery)
		{
			if (Child->ComponentHasTag(TEXT("deep_gallery"))) { return true; }
			continue;
		}
		if (bGrade ? Child->ComponentHasTag(TEXT("gray_descent")) || Child->ComponentHasTag(TEXT("warm_descent"))
			: Child->ComponentHasTag(TEXT("warm_passage")) || Child->ComponentHasTag(TEXT("gray_bend")))
		{
			return true;
		}
	}
	return false;
}

bool AcRetiredMarkers::IsCoveredByQuartz(const USceneComponent& Shell, uint32 SetupId, const FVector& MarkerLocation)
{
	const FVector Local = Shell.GetComponentTransform().InverseTransformPosition(MarkerLocation);
	if (!CanReplaceWithQuartz(Shell, SetupId, Local)) { return false; }
	for (const USceneComponent* Child : Shell.GetAttachChildren())
	{
		if (!IsValid(Child) || !Child->IsVisible() || !Child->ComponentHasTag(TEXT("MattekarQuartzLight"))) { continue; }
		const UPointLightComponent* Glow = Cast<UPointLightComponent>(Child);
		if (Glow && Glow->Intensity > 0.f && Glow->bAffectsWorld &&
			FVector::DistSquared(Glow->GetComponentLocation(), MarkerLocation) < FMath::Square(.75f * Glow->AttenuationRadius))
		{
			return true;
		}
	}
	return false;
}

bool AcRetiredMarkers::IsOwned(const FAcEnvCell& Cell, uint32 FullCellId, const FAcScenePlacement& Placement,
	TFunctionRef<const FAcEnvCell*(uint16)> FindCell)
{
	for (const FAcOwnedMarker& Owned : OwnedMarkers)
	{
		if (Owned.CellId == FullCellId && Owned.PlacementId == Placement.PlacementId && Owned.ModelId == Placement.ModelId)
		{
			return true;
		}
	}
	// The stone-and-timber set's corner passage torch owns the white floor marker in its long arm.
	return AcDrudgeCitadel::IsRetiredCornerMarker(Cell, Placement.ModelId, FindCell);
}
