// Remastered items where the world hangs the bare part (#9069): retail decorates dungeon walls and racks with a weapon's
// or shield's GfxObj itself instead of its Setup, so no Setup id leads to the payload.

#include "AcItemReplacement.h"

#include "AcRuntimeRigidAnimation.h"
#include "AcSetupPartTable.h"
#include "Containers/Map.h"

struct FAcPlacedItem
{
	uint32 GfxObjId = 0;
	/** The part the item's Setup draws: GfxObjId itself, or the full-detail mesh it is a lower LOD of. */
	uint32 PartGfxObjId = 0;
	uint32 SetupId = 0;
	/** For a payload fitted askew in its Setup: the turn about the part's X axis, then the shift, that hang it as retail's. */
	double CorrectionDegrees = 0.0;
	FVector CorrectionCm{FVector::ZeroVector};
};

// Reviewed by hand, never derived at run time: a mesh can be shared by items with different skins, and a lower LOD by
// different items, so an id relationship alone does not choose a finish. Each row's mesh was compared with its Setup's
// (the same vertices, UVs and surfaces; for a lower LOD the same surfaces and extent) and its payload looked at beside
// it. A mesh with no exact equivalent has no row and stays retail. The wall weapons with a placed-prop role
// (AcAuthoredPropPolicy.h: long sword, battle axe, dagger, scimitar, simi, yari, quarter staff, knife) are drawn by it.
static const FAcPlacedItem AcPlacedItems[] =
{
	{0x0100029E, 0x0100029E, 0x02000126}, // lugian-axe
	// The payload's haft leans 19 degrees off retail's; drop the correction when the payload is refitted.
	{0x010002A1, 0x010002A1, 0x02000127, 18.96, FVector(0.03, 2.54, -0.67)}, // hand-axe
	{0x010002A5, 0x010002A5, 0x0200012B}, // club
	{0x010002BB, 0x010002BB, 0x02000136}, // tachi
	{0x010002BE, 0x010002BE, 0x02000134}, // jitte
	{0x010002C0, 0x010002C0, 0x02000137}, // katar
	{0x010002C3, 0x010002C3, 0x0200013A}, // mace
	{0x010002C7, 0x010002C7, 0x02000138}, // khanjar
	{0x010002CC, 0x010002CC, 0x0200013C}, // morning-star
	{0x010002CE, 0x010002CE, 0x0200086C}, // rapier
	{0x010002DE, 0x010002DE, 0x02000141}, // silifi
	{0x010002E3, 0x010002E3, 0x02000144}, // spear
	{0x010002EB, 0x010002EB, 0x02000146}, // broad-sword
	{0x010002EC, 0x010002EC, 0x02000147}, // ken
	{0x010002F0, 0x010002F0, 0x02000148}, // short-sword
	{0x010002F8, 0x010002F8, 0x0200014B}, // takuba
	{0x010002FB, 0x010002FB, 0x0200014E}, // war-hammer
	{0x01000300, 0x01000300, 0x0200014D}, // yaoji
	{0x01000302, 0x01000302, 0x020001C7}, // jambiya
	{0x01000303, 0x01000303, 0x02000135}, // kasrullah
	{0x01000305, 0x01000305, 0x02000164}, // kite-shield
	{0x01000307, 0x01000307, 0x02000161}, // tower-shield
	{0x01000450, 0x01000450, 0x02000162}, // round-shield
	{0x0100056B, 0x0100056B, 0x0200017C}, // wand
	{0x01000B6E, 0x01000B6E, 0x0200024E}, // staff
	{0x0100189A, 0x0100189A, 0x02000620}, // gharundim-wand
	{0x0100189C, 0x0100189C, 0x0200061F}, // sho-wand
	{0x01001A7A, 0x01001A7A, 0x02000725}, // peerless-atlan-staff
	{0x01001A7B, 0x01001A7B, 0x02000726}, // peerless-atlan-sword
	{0x01001A7D, 0x01001A7D, 0x02000724}, // peerless-atlan-spear
	{0x01001A7E, 0x01001A7E, 0x02000720}, // peerless-atlan-axe
	{0x01001A7F, 0x01001A7F, 0x02000722}, // peerless-atlan-claw
	{0x01001C81, 0x01001C81, 0x0200086D}, // olthoi-sword
	{0x01001CDF, 0x01001CDF, 0x020008A0}, // naginata
	{0x0100212F, 0x0100212F, 0x02000A12}, // staff-of-clarity
	{0x010021B4, 0x010021B4, 0x02000A33}, // diamond-shield
	{0x0100269E, 0x0100269E, 0x02000AEC}, // exquisite-elari-wood-bow
	{0x010026A5, 0x010026A5, 0x02000AF1}, // tewhate
	{0x010026A8, 0x010026A8, 0x02000AF2}, // okane
	{0x010026AB, 0x010026AB, 0x02000AF3}, // waaika
	{0x010026AE, 0x010026AE, 0x02000AF4}, // taiaha
	{0x010026B2, 0x010026B2, 0x02000AF5}, // hoeroa
	{0x0100275C, 0x0100275C, 0x02000B51}, // osseous-mace
	{0x010027BE, 0x010027BE, 0x02000B78}, // banderling-wand
	{0x010027BF, 0x010027BF, 0x02000B79}, // drudge-wand
	{0x010027C2, 0x010027C2, 0x02000B7B}, // skull-wand
	{0x010027E9, 0x010027E9, 0x02000B7A}, // mosswart-wand
	{0x01002820, 0x01002820, 0x02000BB9}, // atlatl
	{0x010029BD, 0x010029BD, 0x02000CE3}, // good-isparian-wand
	{0x01002A50, 0x01002A50, 0x02000D75}, // impious-staff
	{0x01002A51, 0x01002A51, 0x02000D76}, // covenant-shield
	{0x01002C16, 0x01002C16, 0x02000E2F}, // quarter-staff-new
	{0x01002D7C, 0x01002D7C, 0x02000ED7}, // society-wand-of-acid
	{0x01002EAB, 0x01002EAB, 0x02000F68}, // renegade-bow
	{0x01002EAE, 0x01002EAE, 0x02000F69}, // renegade-crossbow
	{0x01002F20, 0x01002F20, 0x02000F8D}, // superior-shield
	{0x010031B3, 0x010031B3, 0x02001069}, // bladed-bow-of-impaling
	{0x010032EB, 0x010032EB, 0x020010D5}, // chorizite-veined-shield
	{0x01003335, 0x01003335, 0x020010DE}, // biting-ballistae
	{0x0100345F, 0x0100345F, 0x0200114C}, // noble-brace
	{0x01003462, 0x01003462, 0x0200114D}, // noble-war-maul
	{0x01003465, 0x01003465, 0x0200114E}, // noble-longbow
	{0x01003468, 0x01003468, 0x0200114F}, // noble-crossbow
	{0x0100346B, 0x0100346B, 0x02001150}, // noble-stilleto
	{0x0100346E, 0x0100346E, 0x02001151}, // noble-katar
	{0x01003471, 0x01003471, 0x02001152}, // noble-morning-star
	{0x01003474, 0x01003474, 0x02001153}, // noble-swordstaff
	{0x01003479, 0x01003479, 0x02001154}, // noble-quarterstaff
	{0x0100347A, 0x0100347A, 0x02001155}, // noble-rapier
	{0x0100347D, 0x0100347D, 0x02001156}, // noble-sceptre
	{0x010038CD, 0x010038CD, 0x02001306}, // war-bow
	{0x010038CE, 0x010038CE, 0x02001307}, // arbalest
	{0x010038D2, 0x010038D2, 0x0200130B}, // spadone
	{0x0100391F, 0x0100391F, 0x02001315}, // spada
	{0x01003923, 0x01003923, 0x02001319}, // sabra
	{0x010039A9, 0x010039A9, 0x0200133F}, // quadrelle
	{0x010039AA, 0x010039AA, 0x02001340}, // partizan
	{0x01003A46, 0x01003A46, 0x02001398}, // hatchet

	// Lower LODs placed as scenery: retail draws these copies in reduced detail at any distance.
	{0x010002A4, 0x0100029D, 0x02000125}, // battle-axe
	{0x010002AE, 0x01000309, 0x0200012F}, // dagger
	{0x010002C2, 0x010002BB, 0x02000136}, // tachi
	{0x010002DB, 0x01000305, 0x02000164}, // kite-shield
	{0x010002EA, 0x010002EB, 0x02000146}, // broad-sword
	{0x010002ED, 0x010002EC, 0x02000147}, // ken
	{0x010002F3, 0x010002E9, 0x02000065}, // long-sword
	{0x010002F5, 0x010002F8, 0x0200014B}, // takuba
	{0x010002FA, 0x01000300, 0x0200014D}, // yaoji
	{0x010008A3, 0x010002C9, 0x0200013B}, // dabus
	{0x01001A9A, 0x01001A7A, 0x02000725}, // peerless-atlan-staff
	{0x01001AA2, 0x01001A7E, 0x02000720}, // peerless-atlan-axe
	{0x0100346A, 0x01003468, 0x0200114F}, // noble-crossbow

	// The plain steel blade the Singularity Sword's Setup draws. The payload is authored on those surfaces (steel,
	// brass, brown grip): the Singularity look is the wielded item's palette and particles, which a static has none of.
	{0x01000298, 0x01000298, 0x020009E9}, // singularity-sword
	{0x01000299, 0x01000298, 0x020009E9}, // singularity-sword
};

static const FAcPlacedItem* AcFindPlacedItem(uint32 GfxObjId)
{
	static const TMap<uint32, const FAcPlacedItem*> ByGfxObj = []
	{
		TMap<uint32, const FAcPlacedItem*> Map;
		for (const FAcPlacedItem& Item : AcPlacedItems)
		{
			Map.Add(Item.GfxObjId, &Item);
		}
		return Map;
	}();
	return ByGfxObj.FindRef(GfxObjId);
}

uint32 AcItemReplacement::FindPlacedItemSetup(uint32 GfxObjId)
{
	const FAcPlacedItem* Item = AcFindPlacedItem(GfxObjId);
	return Item ? Item->SetupId : 0;
}

bool AcItemReplacement::FindPlacedPose(uint32 GfxObjId, FTransform& OutTransform)
{
	const FAcPlacedItem* Item = AcFindPlacedItem(GfxObjId);
	const FAcRuntimeRigidRigData* Setup = Item ? AcSetupPartTable::Find(Item->SetupId) : nullptr;
	// The row holds only for the Setup it was reviewed against: one that draws another part (a custom DAT) stays retail.
	if (!Setup || Setup->Parts.Num() != 1 || Setup->Parts[0].GfxId != Item->PartGfxObjId)
	{
		return false;
	}
	OutTransform = AcSetupPartTable::PartTransform(Setup->Parts[0]).Inverse() *
		FTransform(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Item->CorrectionDegrees)), Item->CorrectionCm);
	return true;
}
