#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"
#include "Math/Transform.h"

namespace AcCore { struct FDatCellStruct; struct FDatGfxObjDrawing; struct FDatGfxObjSurfaceData; }
struct FAcEnvCell;
struct FAcRuntimeStaticMeshData;

namespace AcDatRoom
{
	void FillGeometry(const AcCore::FDatCellStruct& Shape, FAcEnvCell& OutCell,
		FAcRuntimeStaticMeshData* OutMesh = nullptr);

	/**
	 * What the local export says about one room: does it draw the room's shape and surfaces?
	 * The lookups are references: bind named callables that outlive the struct, never temporaries.
	 */
	struct FExportCoverage
	{
		/** The export's slot table for the room's shape (slot name -> surface index); null when absent. */
		const TMap<FName, int32>* Slots = nullptr;
		/** False for a legacy cooked install, which has slot tables but no runtime room archive. */
		bool bHasArchive = false;
		TFunctionRef<bool(uint32 ShapeKey)> HasShapeMesh;
		TFunctionRef<bool(uint32 SurfaceId)> HasSurfaceBinding;
	};

	/**
	 * Whether a room draws from the DATs instead of the export's dressed shape. A server-patched
	 * cell (or one the export lacks) keeps its Remastered dressing when the export covers its shape
	 * and every surface it draws (#8330); a replaced Environment record makes that shape stale.
	 */
	bool RequiresDatRoom(const FExportCoverage& Export, uint32 ShapeKey, const TArray<uint32>& Surfaces,
		bool bServerCell, bool bEnvironmentPatched);
}

namespace AcDatMeshGeometry
{
	using FSections = TMap<uint32, TArray<uint32>>;
	void AppendGfxObj(const AcCore::FDatGfxObjDrawing& GfxObj, const AcCore::FDatGfxObjSurfaceData& Surfaces,
		const FTransform& Transform, FAcRuntimeStaticMeshData& OutMesh, FSections& OutSections);
	void FinishSections(FSections& Sections, FAcRuntimeStaticMeshData& OutMesh);
}
