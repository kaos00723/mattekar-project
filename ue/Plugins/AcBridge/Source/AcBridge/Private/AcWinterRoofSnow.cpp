#include "AcWinterRoofSnow.h"

#include "AcSeasonAssets.h"
#include "AcBridgeLog.h"
#include "AcDungeonAmbientChannels.h"
#include "AcHoltburgDetailMesh.h"
#include "AcWinterRoofSnowMesh.h"
#include "AcWinterSpindrift.h"
#include "AcWorldStreamer.h"
#include "AcWorldStreamerTurfDials.h"
#include "Async/Async.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Math/Interval.h"
#include "MeshDescription.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshResources.h"
#include "Util/AcMeshCollision.h"
#include "Util/AcWinterCap.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

struct FAcWinterRoofSnowResult
{
	AcHoltburgDetailMesh::FRenderData RenderData;
	AcWinterRoofSnowMesh::FStats Stats;
	TOptional<AcSpindrift::FRoofRun> Ridge;
	double Milliseconds = 0.0;
};

static const TCHAR* const RoofSnowSlabMaterialPath = AcSeasonAssets::WinterRoofSnowMaterial;
// The prevailing winter wind blows from the north-west: AC north is UE -Y.
static const FVector RoofSnowWindFromWorld = FVector(-1.0, -1.0, 0.0).GetSafeNormal();
// A placement's dressing attaches over several ticks; allow time for the detail to arrive.
static constexpr double RoofSnowSettleSeconds = 1.5;
static constexpr int32 RoofSnowMaxInFlight = 2;
static constexpr int32 RoofSnowMaxCapturedTriangles = 600000;

static bool IsRoofSnowDrawnMesh(const UStaticMeshComponent& Component)
{
	const UStaticMesh* Mesh = Component.GetStaticMesh();
	if (!Mesh) { return false; }
	// The mirrored forge has no shell. Only the plinth and the shielding bowl
	// participate in its cap. Leave the fittings and liquid out of both capture
	// and tint suppression, even when their bounds overlap the plinth.
	if (Component.ComponentHasTag(TEXT("MattekarAuthoredProp")) && Mesh->GetName().StartsWith(TEXT("SM_alchemy_forge_")))
	{
		const FName Name = Mesh->GetFName();
		if (Name != TEXT("SM_alchemy_forge_stone") && Name != TEXT("SM_alchemy_forge_wood") &&
			Name != TEXT("SM_alchemy_forge_crucible")) { return false; }
	}
	// Plain and instanced meshes only: the fire kits, smoke cards and particle primitives subclass it.
	const UClass* Class = Component.GetClass();
	return (Class == UStaticMeshComponent::StaticClass() || Class == UInstancedStaticMeshComponent::StaticClass() ||
			Class == UHierarchicalInstancedStaticMeshComponent::StaticClass()) &&
		Component.IsRegistered() && Component.IsVisible() && !Component.bHiddenInGame &&
		!Component.ComponentHasTag(UAcWinterRoofSnow::SlabTag);
}

void UAcWinterRoofSnow::Register(AActor& Placement, float Affinity, uint32 Seed, float DockDistanceM, bool bBridge)
{
	// A mirrored fixture can reattach its presentation, and a placed one already registered.
	if (Placement.GetClass() != AActor::StaticClass())
	{
		for (const TPair<uint32, FPlacement>& Pair : Placements)
		{
			if (Pair.Value.Actor == &Placement) { return; }
		}
	}
	FPlacement& Entry = Placements.Add(NextKey++);
	Entry.Actor = &Placement;
	const USceneComponent* Root = Placement.GetRootComponent();
	const double Radius = Root ? Root->Bounds.SphereRadius : 0.0;
	// Long walls and beams need their top strip only in the foreground.
	const bool bBroad = Root && FMath::Min(Root->Bounds.BoxExtent.X, Root->Bounds.BoxExtent.Y) > 260.0;
	Entry.RangeCm = Radius > 700.0 && bBroad ? 13000.0f : Radius > 100.0 ? 6500.0f : 4000.0f;
	Entry.Affinity = Affinity;
	Entry.Seed = Seed;
	Entry.DockDistanceM = DockDistanceM;
	Entry.bBridge = bBridge;
	Entry.ReadyAt = FPlatformTime::Seconds() + RoofSnowSettleSeconds;
}

namespace
{
	struct FRoofPart
	{
		TArray<FVector3f> Positions;
		TArray<uint32> Indices;
		TArray<FTransform3f> Instances;
		TArray<FInt32Interval> Sections;
		bool bTakesSnow = true;
	};
}

// Only the game thread touches the component and render buffers. Bulk-copy the indexed data
// once per component. Transform, expand instances and rasterise on the worker.
static bool CaptureRoofPart(const UStaticMeshComponent& Component, const FTransform& Placement,
	bool bProxy, TArray<FRoofPart>& OutParts, int32& InOutTriangles)
{
	const UStaticMesh* Mesh = Component.GetStaticMesh();
	// Enforce cooked access in PIE and -game too. Editor data must not hide a missing surface.
	if (!Mesh || !Mesh->bAllowCPUAccess) { return false; }
	const FStaticMeshRenderData* Render = Mesh->GetRenderData();
	if (!Render || Render->LODResources.IsEmpty() || Render->CurrentFirstLODIdx != 0) { return false; }
	const FStaticMeshLODResources& Lod = Render->LODResources[0];
	const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
	if (!Positions.GetAllowCPUAccess() || !Positions.GetVertexData() || !Lod.IndexBuffer.GetAllowCPUAccess() ||
		Positions.GetStride() != sizeof(FVector3f) || Lod.IndexBuffer.GetNumIndices() == 0) { return false; }

	FRoofPart Part;
	// The hot bowl shields the centre of the forge. Only its stone and timber plinth collects snow.
	Part.bTakesSnow = Mesh->GetFName() != TEXT("SM_alchemy_forge_crucible");
	int32 Triangles = 0;
	for (const FStaticMeshSection& Section : Lod.Sections)
	{
		if (!bProxy)
		{
			const UMaterialInterface* Finish = Component.GetMaterial(Section.MaterialIndex);
			const UMaterial* Base = Finish ? Finish->GetMaterial_Concurrent() : nullptr;
			if (!Base) { continue; }
			const EBlendMode Blend = Finish->GetBlendMode();
			const FMaterialShadingModelField Shading = Finish->GetShadingModels();
			// Hidden shell slots, leaf cards, transparent effects and the ground surround hold no slab.
			if ((Blend != BLEND_Opaque && Blend != BLEND_Masked) || (Blend == BLEND_Masked && Finish->IsTwoSided()) ||
				Shading.HasShadingModel(MSM_TwoSidedFoliage) || Shading.HasShadingModel(MSM_Subsurface) ||
				Base->GetName().Contains(TEXT("Hidden")) || Base->GetName().Contains(TEXT("Surround"))) { continue; }
		}
		Part.Sections.Emplace(Section.FirstIndex, Section.FirstIndex + 3 * Section.NumTriangles);
		Triangles += Section.NumTriangles;
	}
	if (!Triangles) { return true; }
	if (const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(&Component))
	{
		for (int32 Index = 0; Index < Instanced->GetInstanceCount(); ++Index)
		{
			FTransform Instance = FTransform::Identity;
			if (Instanced->GetInstanceTransform(Index, Instance, true))
			{
				Part.Instances.Emplace(Instance.GetRelativeTransform(Placement));
			}
		}
	}
	else
	{
		Part.Instances.Emplace(Component.GetComponentTransform().GetRelativeTransform(Placement));
	}
	if (Part.Instances.IsEmpty()) { return true; }
	if (Triangles > (RoofSnowMaxCapturedTriangles - InOutTriangles) / Part.Instances.Num()) { return false; }
	InOutTriangles += Triangles * Part.Instances.Num();
	Part.Positions.SetNumUninitialized(Positions.GetNumVertices());
	FMemory::Memcpy(Part.Positions.GetData(), Positions.GetVertexData(), Part.Positions.Num() * sizeof(FVector3f));
	Lod.IndexBuffer.GetCopy(Part.Indices);
	OutParts.Add(MoveTemp(Part));
	return true;
}

// A partial slab would suppress material snow even on overlapping pieces we
// couldn't read. A successful but empty capture cannot fill those gaps either.
static void AddRoofShellOrDiscard(const UStaticMeshComponent* Source, const FTransform& Transform,
	TArray<FRoofPart>& InOutParts, int32& InOutTriangles)
{
	const int32 Before = InOutTriangles;
	if (!Source || !CaptureRoofPart(*Source, Transform, true, InOutParts, InOutTriangles) || InOutTriangles == Before)
	{
		InOutParts.Reset();
		InOutTriangles = 0;
	}
}

static void ExpandRoofParts(const TArray<FRoofPart>& Parts, TArray<AcWinterRoofSnowMesh::FTriangle>& OutTriangles)
{
	for (const FRoofPart& Part : Parts)
	{
		for (const FTransform3f& Instance : Part.Instances)
		{
			for (const FInt32Interval& Section : Part.Sections)
			{
				for (int32 Index = Section.Min; Index + 2 < Section.Max; Index += 3)
				{
					OutTriangles.Add({Instance.TransformPosition(Part.Positions[Part.Indices[Index]]),
						Instance.TransformPosition(Part.Positions[Part.Indices[Index + 1]]),
						Instance.TransformPosition(Part.Positions[Part.Indices[Index + 2]]), Part.bTakesSnow});
				}
			}
		}
	}
}

UMaterialInterface* UAcWinterRoofSnow::ResolveMaterial()
{
	if (!bMaterialResolved)
	{
		bMaterialResolved = true;
		Material = LoadObject<UMaterialInterface>(nullptr, RoofSnowSlabMaterialPath);
		if (!Material)
		{
			UE_LOG(LogAcWorldStream, Warning, TEXT("Winter roof snow: %s is missing; roofs keep only their material cap"),
				RoofSnowSlabMaterialPath);
		}
	}
	return Material;
}

// Remastered architecture receives a quarter of the outdoor sky fill. Snow
// needs the same fill as the ground and the slab, even beyond slab range.
// Never relight a mixed wall/roof mesh, prop or a ledge with a little dust.
static bool IsSnowRoof(const UStaticMeshComponent& Component)
{
	// Only additions have a fixed architecture channel set. Present() hides
	// them in Classic. It owns the source mesh's channels across mode switches,
	// even when a replacement roof finish happens to cover every source slot.
	if (!Component.ComponentHasTag(TEXT("MattekarTavernAuthored")) &&
		!Component.ComponentHasTag(TEXT("MattekarTownSurround")))
	{
		return false;
	}
	const FLightingChannels& Channels = Component.LightingChannels;
	if (!Channels.bChannel0 || !Channels.bChannel1 || Channels.bChannel2) { return false; }
	const FCustomPrimitiveData& Data = Component.GetCustomPrimitiveData();
	if (!Data.Data.IsValidIndex(AcWinterCap::AffinityDataIndex) || Data.Data[AcWinterCap::AffinityDataIndex] <= 0.0f)
	{
		return false;
	}
	static const FName RoofDepth(TEXT("WinterRoofMinDepth"));
	const int32 Slots = Component.GetNumMaterials();
	for (int32 Slot = 0; Slot < Slots; ++Slot)
	{
		const UMaterialInterface* Material = Component.GetMaterial(Slot);
		float Depth = 0.0f;
		if (!Material || !Material->GetScalarParameterValue(RoofDepth, Depth)) { return false; }
	}
	return Slots > 0;
}

void UAcWinterRoofSnow::FPlacement::SetRoofLighting(bool bWinter)
{
	if (bWinter == bWinterLighting) { return; }
	bWinterLighting = bWinter;
	if (bWinter)
	{
		TInlineComponentArray<UStaticMeshComponent*> Components(Actor.Get());
		for (UStaticMeshComponent* Component : Components)
		{
			if (Component && IsSnowRoof(*Component))
			{
				SnowLitRoofs.Add(Component);
				Component->SetLightingChannels(true, false, false);
			}
		}
	}
	else
	{
		for (const TWeakObjectPtr<UStaticMeshComponent>& Roof : SnowLitRoofs)
		{
			if (UStaticMeshComponent* Component = Roof.Get()) { AcDungeonAmbientChannels::SelectArchitecture(*Component); }
		}
		SnowLitRoofs.Reset();
	}
}

// Generate at the outer limit, then dissolve over the cap as the player
// approaches. Use the same player distance as streaming, including on exit.
static float RoofCoverWeight(double DistanceSquared, float RangeCm)
{
	if (DistanceSquared >= FMath::Square(RangeCm)) { return 0.0f; }
	const float FullCm = RangeCm * 0.80f;
	if (DistanceSquared <= FMath::Square(FullCm)) { return 1.0f; }
	return 1.0f - FMath::SmoothStep(FullCm, RangeCm, static_cast<float>(FMath::Sqrt(DistanceSquared)));
}

void UAcWinterRoofSnow::FPlacement::SetCoverWeight(float Weight)
{
	if (Weight == CoverWeight) { return; }
	if (UStaticMeshComponent* Cover = Slab.Get())
	{
		// Slot zero belongs to the slab alone (M_WinterRoofSnow.RoofSnowWeight).
		Cover->SetCustomPrimitiveDataFloat(0, Weight);
		if ((Weight > 0.0f) != (CoverWeight > 0.0f)) { Cover->SetVisibility(Weight > 0.0f); }
	}
	// Keep the underlying cap intact wherever the slab still lets it through.
	if ((Weight == 1.0f) != (CoverWeight == 1.0f)) { SuppressCaps(Weight == 1.0f); }
	CoverWeight = Weight;
}

void UAcWinterRoofSnow::FPlacement::SuppressCaps(bool bSuppress)
{
	// The material is the distant substitute for the slab. Leaving both on paints
	// wind-scoured shingles white. Restore each part's own value on hide or eviction.
	constexpr int32 Slot = AcWinterCap::AffinityDataIndex;
	if (!bSuppress)
	{
		for (const FCoveredPart& Part : CoveredParts)
		{
			if (UStaticMeshComponent* Component = Part.Component.Get())
			{
				Component->SetCustomPrimitiveDataFloat(Slot, Part.Affinity);
			}
		}
		CoveredParts.Reset();
		return;
	}
	UStaticMeshComponent* Cover = Slab.Get();
	if (!Cover) { return; }
	// Use the drawn pieces even when the generated shell supplied their geometry.
	TInlineComponentArray<UStaticMeshComponent*> Components(Cover->GetOwner());
	const FBox Bounds = Cover->Bounds.GetBox();
	for (UStaticMeshComponent* Component : Components)
	{
		if (!Component || !IsRoofSnowDrawnMesh(*Component) || !Bounds.Intersect(Component->Bounds.GetBox())) { continue; }
		const FCustomPrimitiveData& Data = Component->GetCustomPrimitiveData();
		if (Data.Data.IsValidIndex(Slot) && Data.Data[Slot] > 0.0f)
		{
			CoveredParts.Add({Component, Data.Data[Slot]});
			Component->SetCustomPrimitiveDataFloat(Slot, 0.0f);
		}
	}
}

void UAcWinterRoofSnow::Tick(float WinterWeight, double NowSeconds, const FVector& Viewer)
{
	const bool bWinter = WinterWeight > 0.0f;
	// Material caps carry the distant view. Retain a wider ring so riding back and forth
	// near the limit does not keep rebuilding the same roofs.
	double Nearest = MAX_dbl;
	uint32 Key = 0;
	for (auto It = Placements.CreateIterator(); It; ++It)
	{
		FPlacement& Placement = It.Value();
		const AActor* Actor = Placement.Actor.Get();
		const double Distance = Actor ? FVector::DistSquared2D(Viewer, Actor->GetActorLocation()) : MAX_dbl;
		if (Actor && NowSeconds >= Placement.ReadyAt)
		{
			Placement.SetRoofLighting(bWinter);
		}
		if (Placement.State == EState::Built && Distance > FMath::Square(Placement.RangeCm + 2000.0f))
		{
			Placement.SetCoverWeight(0.0f);
			if (UStaticMeshComponent* Slab = Placement.Slab.Get()) { Slab->DestroyComponent(); }
			Placement.Slab.Reset();
			PowderSites.Remove(It.Key());
			ResidentTriangles -= Placement.Triangles;
			--ResidentSlabs;
			Placement.State = EState::Settling;
		}
		else if (Placement.State == EState::Built)
		{
			Placement.SetCoverWeight(SeasonCover(WinterWeight) * RoofCoverWeight(Distance, Placement.RangeCm));
		}
		if (!Actor)
		{
			It.RemoveCurrent();
			continue;
		}
		if (!bWinter || Placement.State != EState::Settling || Actor->IsHidden() ||
			NowSeconds < Placement.ReadyAt || Distance > FMath::Square(Placement.RangeCm) || Distance >= Nearest) { continue; }
		Key = It.Key();
		Nearest = Distance;
	}
	if (Key && InFlight < RoofSnowMaxInFlight && ResidentSlabs < 90 && ResidentTriangles < 280000 && ResolveMaterial())
	{
		Start(Key, Placements.FindChecked(Key));
	}
}

static void ConfigureRoofSnowProfile(const USceneComponent& Root, AcWinterRoofSnowMesh::FSettings& Settings)
{
	Settings.bSweptEaves = Root.ComponentHasTag(TEXT("ShoTowerBound")) ||
		Root.ComponentHasTag(TEXT("ShoGatewayBound"));
	// Local to the authored shells. Leave the deck, doors and lantern string clear.
	if (Root.ComponentHasTag(TEXT("AcSource_0x01000C17")))
	{
		static const AcWinterRoofSnowMesh::FDripSite Tavern[] = {
			{{515, 581, 360}}, {{515, 740, 360}}, {{515, 987, 360}}, {{515, 1040, 360}},
			{{635, 515, 360}, 0.6f}, {{-822, 515, 360}}, {{-1015, 515, 360}},
			{{-515, 635, 360}}, {{-515, 941, 360}}};
		Settings.DripSites = Tavern;
	}
	else if (Root.ComponentHasTag(TEXT("ShoTowerBound")))
	{
		static const AcWinterRoofSnowMesh::FDripSite Tower[] = {
			{{-317, 1215, 790}}, {{-86, 1215, 790}}, {{135, 1215, 790}}, {{315, 1215, 790}},
			{{461, 1135, 790}}, {{697, 900, 790}}, {{-615, 985, 790}}, {{-1215, 185, 790}},
			{{1215, -240, 790}}, {{-305, -1215, 790}}, {{198, -1215, 790}}};
		Settings.DripSites = Tower;
	}
	if (Root.ComponentHasTag(TEXT("BronzeMonumentAttached")))
	{
		// Smooth bronze sheds snow much sooner than shingles. The flared skirt
		// is 53-58 degrees. Keep just a dusting on the near-level ledges.
		Settings.BareSlope = 0.87f;
		Settings.FullSlope = 0.97f;
		Settings.ThicknessCm = 6.0f;
		Settings.MaxBuildupCm = 2.0f;
	}
}

// Take terrain samples on the game thread. The mesher can then recognise a
// landing at grade without touching the world or a rebasing actor on the worker.
static void CaptureDeckApproaches(const UAcWorldStreamer& Streamer, const UStaticMeshComponent& Root,
	AcWinterRoofSnowMesh::FSettings& Settings)
{
	const UStaticMesh* Shell = Root.GetStaticMesh();
	if (!Shell) { return; }
	const FBox Bounds = Shell->GetBoundingBox();
	const FVector Span = Bounds.GetSize();
	if (FMath::Min(Span.X, Span.Y) < 100.0 || FMath::Max(Span.X, Span.Y) < 160.0) { return; }
	FTransform Absolute = Root.GetComponentTransform();
	Absolute.AddToTranslation(FVector(Root.GetWorld()->OriginLocation));
	for (int32 Y = 0; Y <= 4; ++Y)
	{
		for (int32 X = 0; X <= 4; ++X)
		{
			const FVector Local = Bounds.Min + FVector(Span.X * X / 4.0, Span.Y * Y / 4.0, 0.0);
			FVector Point = Absolute.TransformPosition(Local);
			float Ground = 0.0f;
			if (Streamer.GetTerrainHeightAtAcCm(Point.X, -Point.Y, Ground))
			{
				Point.Z = Ground;
				Settings.Approaches.Emplace(Absolute.InverseTransformPosition(Point));
			}
		}
	}
	const float Strength = AcWorldStreamerTurf::TrafficWear();
	if (Streamer.GetTownWear() && Strength > 0.0f)
	{
		Settings.TownWear = [Absolute, Strength, Wear = Streamer.GetTownWear()](const FVector3f& Vertex)
		{
			const FVector Point = Absolute.TransformPosition(FVector(Vertex));
			constexpr double Block = FAcTownWearArtifact::Side * FAcTownWearArtifact::TexelCm;
			const int32 X = FMath::FloorToInt32(Point.X / Block);
			const int32 Y = FMath::FloorToInt32(-Point.Y / Block);
			if (X < 0 || Y < 0 || X > 255 || Y > 255) { return 0.0f; }
			return Strength * Wear->Sample((X << 8) | Y, Point.X - Block * X, -Point.Y - Block * Y);
		};
	}
}

// A balcony's posts and rails can be placements of their own (#8156). Hand the mesher every thin, railing-height
// placement over the host's footprint; it keeps those standing on a top.
static void CaptureStandingBorders(const AActor& Host, const FTransform& Transform, AcWinterRoofSnowMesh::FSettings& Settings)
{
	const USceneComponent* Root = Host.GetRootComponent();
	UWorld* World = Host.GetWorld();
	if (!Root || !World) { return; }
	const FBox HostBox = Root->Bounds.GetBox();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const AActor* Other = *It;
		if (Other == &Host || Other->GetClass() != AActor::StaticClass() || Other->IsHidden()) { continue; }
		const UStaticMeshComponent* Piece = Cast<UStaticMeshComponent>(Other->GetRootComponent());
		const UStaticMesh* Mesh = Piece ? Piece->GetStaticMesh() : nullptr;
		if (!Mesh) { continue; }
		const FBox PieceBox = Piece->Bounds.GetBox();
		if (!HostBox.IsInsideXY(PieceBox.GetCenter()) || PieceBox.Min.Z < HostBox.Min.Z || PieceBox.Min.Z > HostBox.Max.Z)
		{
			continue;
		}
		const FBox Local = Mesh->GetBoundingBox();
		const FTransform ToHost = Piece->GetComponentTransform().GetRelativeTransform(Transform);
		const FVector Extent = Local.GetExtent();
		const FVector Center = ToHost.TransformPosition(Local.GetCenter());
		FVector2f AlongX(FVector2D(ToHost.TransformVector(FVector(Extent.X, 0.0, 0.0))));
		FVector2f AlongY(FVector2D(ToHost.TransformVector(FVector(0.0, Extent.Y, 0.0))));
		if (AlongX.SizeSquared() < AlongY.SizeSquared()) { Swap(AlongX, AlongY); }
		const FBox Upright = Local.TransformBy(ToHost);
		// Posts, rail cards and balusters: thin, and no taller than a railing.
		if (AlongX.IsNearlyZero() || AlongY.Size() > 20.0f || Upright.GetSize().Z > 160.0) { continue; }
		AcWinterRoofSnowMesh::FBorder& Border = Settings.Borders.AddDefaulted_GetRef();
		Border.Center = FVector2f(Center.X, Center.Y);
		Border.Axis = AlongX.GetSafeNormal();
		Border.HalfExtent = FVector2f(AlongX.Size(), AlongY.Size());
		Border.BottomZ = static_cast<float>(Upright.Min.Z);
		Border.TopZ = static_cast<float>(Upright.Max.Z);
	}
}

void UAcWinterRoofSnow::Start(uint32 Key, FPlacement& Placement)
{
	const double BeginCapture = FPlatformTime::Seconds();
	const AActor& Actor = *Placement.Actor.Get();
	const FTransform Transform = Actor.GetActorTransform();
	TInlineComponentArray<UStaticMeshComponent*> Components(&Actor);
	TArray<FRoofPart> Parts;
	int32 InputTriangles = 0;
	bool bMissing = false;
	for (const UStaticMeshComponent* Component : Components)
	{
		if (Component && IsRoofSnowDrawnMesh(*Component))
		{
			bMissing |= !CaptureRoofPart(*Component, Transform, false, Parts, InputTriangles);
		}
	}
	// Authored kits can lose their CPU buffers during cook. Use the underlying DAT shell
	// (including slots hidden by the replacement) when its generated geometry is available.
	if (bMissing)
	{
		AddRoofShellOrDiscard(Cast<UStaticMeshComponent>(Actor.GetRootComponent()), Transform, Parts, InputTriangles);
	}
	if (Parts.IsEmpty())
	{
		Placement.State = EState::Bare;
		return;
	}
	AcWinterRoofSnowMesh::FSettings Settings;
	// The shell-only path has broad, simple faces. Spend the close grid on detailed
	// shingle courses and thatch. The mesher tightens either grid to fit narrow tops.
	Settings.MeshStep = InputTriangles < 2500 ? 10 : 4;
	if (const USceneComponent* Root = Actor.GetRootComponent())
	{
		ConfigureRoofSnowProfile(*Root, Settings);
		if (const UStaticMeshComponent* Shell = Cast<UStaticMeshComponent>(Root))
		{
			if (const UAcWorldStreamer* Streamer = GetTypedOuter<UAcWorldStreamer>())
			{
				CaptureDeckApproaches(*Streamer, *Shell, Settings);
			}
		}
	}
	CaptureStandingBorders(Actor, Transform, Settings);
	Settings.Affinity = Placement.Affinity;
	Settings.DockDistanceM = Placement.DockDistanceM;
	Settings.bBridge = Placement.bBridge;
	Settings.SetWorldWind(Transform, RoofSnowWindFromWorld);
	Settings.Seed = Placement.Seed;
	Placement.State = EState::Building;
	++InFlight;
	TWeakObjectPtr<UAcWinterRoofSnow> WeakThis(this);
	UE_LOG(LogAcWorldStream, Verbose, TEXT("Winter roof capture %s: %d triangles proxy=%d %.3f ms"),
		*Actor.GetName(), InputTriangles, bMissing, (FPlatformTime::Seconds() - BeginCapture) * 1000.0);
	Async(EAsyncExecution::ThreadPool, [WeakThis, Key, Settings, InputTriangles, Parts = MoveTemp(Parts)]()
	{
		const double Begin = FPlatformTime::Seconds();
		TArray<AcWinterRoofSnowMesh::FTriangle> Triangles;
		Triangles.Reserve(InputTriangles);
		ExpandRoofParts(Parts, Triangles);
		TSharedRef<FAcWinterRoofSnowResult> Result = MakeShared<FAcWinterRoofSnowResult>();

		FProcMeshSection Section;
		FMeshDescription Description;
		if (AcWinterRoofSnowMesh::Build(Triangles, Settings, Section, &Result->Stats) &&
			Result->Stats.Triangles <= 120000 &&
			AcHoltburgDetailMesh::BuildDescription(MakeArrayView(&Section, 1), Description))
		{
			Result->RenderData = AcHoltburgDetailMesh::BuildRenderData(Description, 1);
			Result->Ridge = AcSpindrift::FindRidge(Section);
		}
		Result->Milliseconds = (FPlatformTime::Seconds() - Begin) * 1000.0;
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Key, Result]()
		{
			if (UAcWinterRoofSnow* This = WeakThis.Get()) { This->Finish(Key, *Result); }
		});
	});
}

void UAcWinterRoofSnow::Finish(uint32 Key, FAcWinterRoofSnowResult& Result)
{
	--InFlight;
	FPlacement* Placement = Placements.Find(Key);
	AActor* Actor = Placement ? Placement->Actor.Get() : nullptr;
	if (!Actor)
	{
		Placements.Remove(Key);
		return;
	}
	const double BeginAttach = FPlatformTime::Seconds();
	UStaticMesh* Mesh = Result.RenderData.IsValid() && Material
		? AcHoltburgDetailMesh::Create(this, MoveTemp(Result.RenderData), {Material.Get()}, false) : nullptr;
	USceneComponent* Root = Actor->GetRootComponent();
	if (!Mesh || !Root)
	{
		Placement->State = EState::Bare;
		return;
	}
	UStaticMeshComponent* Slab = NewObject<UStaticMeshComponent>(Actor, NAME_None, RF_Transient);
	Slab->SetupAttachment(Root);
	Slab->SetMobility(Root->Mobility);
	Slab->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Slab->SetGenerateOverlapEvents(false);
	Slab->SetCanEverAffectNavigation(false);
	Slab->bAffectDistanceFieldLighting = false;
	Slab->bAffectDynamicIndirectLighting = false;
	Slab->ComponentTags.Add(SlabTag);
	AcUtil::OptOutOfCameraCollision(*Slab);
	Slab->SetStaticMesh(Mesh);
	// A worker may finish after the player moved away. The next tick uses
	// the current distance before the first visible frame.
	Slab->SetVisibility(false);
	Slab->RegisterComponent();
	Placement->Slab = Slab;
	if (Result.Ridge) { PowderSites.Add(Key, *Result.Ridge); }
	Placement->State = EState::Built;
	Placement->Triangles = Result.Stats.Triangles;
	ResidentTriangles += Placement->Triangles;
	++ResidentSlabs;
	UE_LOG(LogAcWorldStream, Verbose, TEXT("Winter roof attach %s: %d triangles %.1f ms worker %.3f ms attach, %d slabs %d triangles resident"),
		*Actor->GetName(), Placement->Triangles, Result.Milliseconds, (FPlatformTime::Seconds() - BeginAttach) * 1000.0,
		ResidentSlabs, ResidentTriangles);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterMonumentSnowTest, "Mattekar.Seasons.WinterRoofSnow.Monument",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterMonumentSnowTest::RunTest(const FString&)
{
	// A 53 degree skirt beneath a flat ledge, in centimetres.
	const TArray<AcWinterRoofSnowMesh::FTriangle> Faces = {
		{{-200, 0, 0}, {200, 0, 0}, {200, 150, 200}},
		{{-200, 0, 0}, {200, 150, 200}, {-200, 150, 200}},
		{{-200, 150, 680}, {200, 150, 680}, {200, 450, 680}},
		{{-200, 150, 680}, {200, 450, 680}, {-200, 450, 680}}};
	UStaticMeshComponent* Root = NewObject<UStaticMeshComponent>();
	for (const bool bMonument : {false, true})
	{
		if (bMonument) { Root->ComponentTags.Add(TEXT("BronzeMonumentAttached")); }
		AcWinterRoofSnowMesh::FSettings Settings;
		ConfigureRoofSnowProfile(*Root, Settings);
		FProcMeshSection Section;
		if (!TestTrue(TEXT("flat top retains snow"), AcWinterRoofSnowMesh::Build(Faces, Settings, Section))) { return false; }
		TestEqual(TEXT("only shingles hold this pitch"), Section.SectionLocalBox.Min.Z < 250.0, !bMonument);
		TestEqual(TEXT("only the monument has a thin ledge cap"), Section.SectionLocalBox.Max.Z < 690.0, bMonument);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofLightingTest, "Mattekar.Seasons.WinterRoofSnow.Lighting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofLightingTest::RunTest(const FString&)
{
	UMaterialInterface* Finish = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Mattekar/Rendition/Holtburg/Tavern/M_Roof.M_Roof"));
	if (!TestNotNull(TEXT("winter roof finish"), Finish)) { return false; }
	UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>();
	Piece->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Piece->SetMaterial(0, Finish);
	Piece->SetCustomPrimitiveDataFloat(AcWinterCap::AffinityDataIndex, 1.0f);
	AcDungeonAmbientChannels::SelectArchitecture(*Piece);
	TestFalse(TEXT("a source keeps presentation-owned channels even with a roof finish"), IsSnowRoof(*Piece));
	Piece->ComponentTags.Add(TEXT("MattekarTavernAuthored"));
	TestTrue(TEXT("a dedicated added roof takes snow lighting"), IsSnowRoof(*Piece));
	Piece->SetCustomPrimitiveDataFloat(AcWinterCap::AffinityDataIndex, 0.0f);
	TestFalse(TEXT("a bare roof keeps architecture lighting"), IsSnowRoof(*Piece));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRoofSnowRangeTest, "Mattekar.Seasons.WinterRoofSnow.Range",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRoofSnowRangeTest::RunTest(const FString&)
{
	for (const float Range : {4000.0f, 6500.0f, 13000.0f})
	{
		TestEqual(TEXT("retained outside range"), RoofCoverWeight(FMath::Square(Range + 500.0f), Range), 0.0f);
		TestEqual(TEXT("no jump at attach"), RoofCoverWeight(FMath::Square(Range), Range), 0.0f);
		TestEqual(TEXT("halfway"), RoofCoverWeight(FMath::Square(Range * 0.9f), Range), 0.5f);
		TestEqual(TEXT("fully covered nearby"), RoofCoverWeight(FMath::Square(Range * 0.7f), Range), 1.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcWinterRoofMissingShellTest,
	"Mattekar.Seasons.WinterRoofSnow.MissingShell",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcWinterRoofMissingShellTest::RunTest(const FString&)
{
	// One readable part, a missing sibling and a shell without cooked CPU buffers.
	TArray<FRoofPart> Parts;
	Parts.AddDefaulted();
	int32 Triangles = 1;
	UStaticMeshComponent* Shell = NewObject<UStaticMeshComponent>();
	Shell->SetStaticMesh(NewObject<UStaticMesh>());
	AddRoofShellOrDiscard(Shell, FTransform::Identity, Parts, Triangles);
	TestTrue(TEXT("a failed shell capture leaves no partial slab to replace material snow"), Parts.IsEmpty());
	TestEqual(TEXT("no triangles queued"), Triangles, 0);
	return true;
}
#endif
