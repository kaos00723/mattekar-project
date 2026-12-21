#include "AcEnvCellEnclosure.h"

#include "AcWorldStreamerTypes.h"

bool AcEnvCellEnclosure::IsBuildingRoom(const TMap<uint32, FAcEnvCell>& Cells, uint32 FullCellId)
{
	const FAcEnvCell* Start = Cells.Find(FullCellId);
	bool bSeenOutside = false;
	if (!Start || !Start->TryGetSeenOutside(bSeenOutside) || bSeenOutside)
	{
		return false;
	}
	const uint32 Block = FullCellId & 0xFFFF0000u;
	TArray<uint32, TInlineAllocator<MaxBuildingRoomCells + 1>> Region{FullCellId};
	bool bOpensOntoSurface = false;
	for (int32 Next = 0; Next < Region.Num(); ++Next)
	{
		const FAcEnvCell* Cell = Cells.Find(Region[Next]);
		if (!Cell)
		{
			continue;
		}
		for (const FAcEnvCellPortal& Portal : Cell->Portals)
		{
			if (Portal.OtherCell == 0xFFFF)
			{
				continue;
			}
			const uint32 OtherId = Block | Portal.OtherCell;
			const FAcEnvCell* Other = Cells.Find(OtherId);
			bool bOtherSeenOutside = false;
			if (!Other || !Other->TryGetSeenOutside(bOtherSeenOutside))
			{
				continue;
			}
			if (bOtherSeenOutside)
			{
				bOpensOntoSurface = true;
			}
			else if (!Region.Contains(OtherId))
			{
				if (Region.Num() == MaxBuildingRoomCells)
				{
					return false;
				}
				Region.Add(OtherId);
			}
		}
	}
	return bOpensOntoSurface;
}
