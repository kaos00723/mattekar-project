#include "AcFarTerrainMesh.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AcSeasonCover.ush"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

// ADR 0062 / #7912: the settled-snow mask the terrain splat's node and the far terrain evaluate (AcSeasonCover.ush),
// run on the CPU over fixtures: where snow lies, where it must not, and that Default is exactly no cover.

static constexpr float Grassland = 1.0f;
static constexpr float PackedDirt = 7.0f;
static constexpr float YellowSand = 10.0f;

/** Potential on open, flat, road-free ground of one type in Winter. */
static float OpenGroundPotential(float Type)
{
	return AcSeasonCoverPotential(1.0f, AcSeasonTypeAffinity(Type, Type, 0.0f), AcSeasonRoadClearance(0.0f, 0.0f),
		AcSeasonSlopeRetention(1.0f), 1.0f, 1.0f);
}

/** The share of a uniform breakup sweep a potential covers (the area it whitens over a uniform noise field). */
static float CoveredShare(float Potential)
{
	constexpr int32 Steps = 1000;
	float Sum = 0.0f;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		Sum += AcSeasonCoverFromBreakup(Potential, (Step + 0.5f) / Steps);
	}
	return Sum / Steps;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonCoverMaskTest,
	"Mattekar.Seasons.TerrainCover.SettledSnowMask",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonCoverMaskTest::RunTest(const FString&)
{
	// Default is exactly no cover and no straw, whatever the ground.
	for (const float Breakup : {0.0f, 0.3f, 1.0f})
	{
		const float Potential = AcSeasonCoverPotential(0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
		TestEqual(TEXT("no winter, no potential"), Potential, 0.0f);
		TestEqual(TEXT("no potential, no cover"), AcSeasonCoverFromBreakup(Potential, Breakup), 0.0f);
		TestEqual(TEXT("no potential, no straw"), AcSeasonStraw(Potential, 0.0f), 0.0f);
	}

	// Grass in Winter: covered nearly everywhere, the highest knolls scoured bare.
	const float GrassPotential = OpenGroundPotential(Grassland);
	TestEqual(TEXT("open flat grass has full potential"), GrassPotential, 1.0f);
	TestEqual(TEXT("ordinary grass is covered"), AcSeasonCoverFromBreakup(GrassPotential, 0.5f), 1.0f);
	TestEqual(TEXT("a scoured knoll is bare"), AcSeasonCoverFromBreakup(GrassPotential, 1.0f), 0.0f);
	const float GrassShare = CoveredShare(GrassPotential);
	TestTrue(FString::Printf(TEXT("grass reads white with a few scoured patches (%.2f)"), GrassShare),
		GrassShare > 0.85f && GrassShare < 0.97f);
	TestTrue(TEXT("bare ground in winter land turns to straw"), AcSeasonStraw(GrassPotential, 0.0f) > 0.9f);
	TestEqual(TEXT("no straw under full cover"), AcSeasonStraw(GrassPotential, 1.0f), 0.0f);

	// Dirt: a broken, patchy cover.
	const float DirtShare = CoveredShare(OpenGroundPotential(PackedDirt));
	TestTrue(FString::Printf(TEXT("packed dirt is about half covered (%.2f)"), DirtShare),
		DirtShare > 0.3f && DirtShare < 0.6f);

	// Places that stay bare.
	TestEqual(TEXT("sand takes none"), OpenGroundPotential(YellowSand), 0.0f);
	TestEqual(TEXT("the road itself is cleared"), AcSeasonRoadClearance(1.0f, 1.0f), 0.0f);
	const float Shoulder = AcSeasonRoadClearance(0.0f, 0.4f);
	TestTrue(FString::Printf(TEXT("a road shoulder is thinned, not cleared (%.2f)"), Shoulder),
		Shoulder > 0.2f && Shoulder < 0.8f);
	// #7943: a road shoulder holds little snow but its grass is as dead as the field's; the road itself never tints.
	const float ShoulderStraw = AcSeasonStraw(
		AcSeasonStrawPotential(1.0f, AcSeasonTypeAffinity(Grassland, Grassland, 0.0f), 0.0f, 1.0f, 1.0f, 1.0f), 0.0f);
	TestTrue(FString::Printf(TEXT("a bare road shoulder is full straw (%.2f)"), ShoulderStraw), ShoulderStraw > 0.9f);
	TestTrue(TEXT("grass stays dry where paving starts to show"),
		AcSeasonStrawPotential(1.0f, 1.0f, 0.30f, 1.0f, 1.0f, 1.0f) > 0.8f);
	TestEqual(TEXT("the road takes no straw"), AcSeasonStrawPotential(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f), 0.0f);
	TestEqual(TEXT("no straw out of winter"), AcSeasonStrawPotential(0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f), 0.0f);
	TestEqual(TEXT("a cliff sheds its snow"), AcSeasonSlopeRetention(0.5f), 0.0f);
	TestEqual(TEXT("flat ground keeps it"), AcSeasonSlopeRetention(1.0f), 1.0f);
	TestEqual(TEXT("nothing under a roof"), AcSeasonCoverPotential(1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f), 0.0f);
	TestEqual(TEXT("nothing where the roof coverage is invalid"),
		AcSeasonCoverPotential(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f), 0.0f);

	// Edges are continuous: across a grass/sand blend the cover never steps up, and it fades in from nothing.
	float Previous = 1.0f;
	bool bMonotonic = true;
	for (int32 Step = 0; Step <= 20; ++Step)
	{
		const float Affinity = AcSeasonTypeAffinity(Grassland, YellowSand, Step / 20.0f);
		const float Cover = AcSeasonCoverFromBreakup(AcSeasonCoverPotential(1.0f, Affinity, 1.0f, 1.0f, 1.0f, 1.0f), 0.4f);
		bMonotonic &= Cover <= Previous + 1e-6f;
		Previous = Cover;
	}
	TestTrue(TEXT("cover falls steadily from grass to sand"), bMonotonic);
	TestEqual(TEXT("and is none on the sand"), Previous, 0.0f);
	TestTrue(TEXT("a vanishing potential gives a vanishing cover"), AcSeasonCoverFromBreakup(1e-4f, 0.0f) < 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonFarTerrainColourTest,
	"Mattekar.Seasons.TerrainCover.FarTerrainColour",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonFarTerrainColourTest::RunTest(const FString&)
{
	using namespace AcFarTerrainMesh;
	// The tiles carry the map colour and their winter cover whatever the season; the material applies the season's
	// eased weight to the cover, so a toggle never rebuilds them (ADR 0062 section 8).
	const uint8 Grass = 1;
	const auto SameGround = [](const FLinearColor& A, const FLinearColor& B)
	{
		return A.R == B.R && A.G == B.G && A.B == B.B;
	};
	TestTrue(TEXT("the colour is exactly the map colour"), SameGround(SeasonalTypeColor(Grass, 1.0f, 1.0f), TypeColor(Grass)));
	TestEqual(TEXT("no cover carries none"), SeasonalTypeColor(Grass, 0.0f, 1.0f).A, 0.0f);
	TestEqual(TEXT("full cover on flat ground carries all of it"), SeasonalTypeColor(Grass, 1.0f, 1.0f).A, 1.0f);
	TestEqual(TEXT("a cliff carries none"), SeasonalTypeColor(Grass, 1.0f, 0.5f).A, 0.0f);
	TestEqual(TEXT("half cover carries half"), SeasonalTypeColor(7, 0.5f, 1.0f).A, 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSnowShadeTest,
	"Mattekar.Seasons.TerrainCover.SnowShade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSnowShadeTest::RunTest(const FString&)
{
	constexpr float Daylight = 1.0f;
	TestEqual(TEXT("sunlit snow is untinted"), AcSnowShade(0.9f, Daylight), 0.0f);
	TestEqual(TEXT("snow turned from the sun is fully tinted"), AcSnowShade(-0.3f, Daylight), 1.0f);
	TestTrue(TEXT("grazing light tints part way"),
		AcSnowShade(0.2f, Daylight) > 0.0f && AcSnowShade(0.2f, Daylight) < 1.0f);
	TestEqual(TEXT("moonlit snow keeps its tint as the moon moves"), AcSnowShade(0.9f, 0.0f), AcSnowShade(-0.3f, 0.0f));
	TestTrue(TEXT("the tint fades in at twilight"), AcSnowShade(0.9f, 0.5f) > 0.0f &&
		AcSnowShade(0.9f, 0.5f) < AcSnowShade(0.9f, 0.0f));
	TestEqual(TEXT("near snow glints"), AcSnowGlintFade(300.0f), 1.0f);
	TestEqual(TEXT("far snow does not"), AcSnowGlintFade(5000.0f), 0.0f);
	return true;
}

#if WITH_EDITORONLY_DATA
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonTerrainMastersTest,
	"Mattekar.Seasons.TerrainCover.MastersCarrySettledSnow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonTerrainMastersTest::RunTest(const FString&)
{
	// Every terrain master -- the streamed splat and each regional copy of it, found as the materials that sample
	// the terrain array -- carries the settled-snow node (ue/Tools/terrain_splat_season.py), reading
	// MPC_AcWorld.SeasonWinter and feeding Classic water directly. A regional rebuild or a new copy without it would
	// leave its region bare in Winter.
	const TCHAR* const SnowDescription = TEXT("ADR 0062 settled winter snow (AcSeasonCover.ush)");
	const UMaterialParameterCollection* WorldCollection = LoadObject<UMaterialParameterCollection>(
		nullptr, TEXT("/Game/Mattekar/RuntimeContent/MPC_AcWorld.MPC_AcWorld"));
	if (!TestNotNull(TEXT("MPC_AcWorld"), WorldCollection))
	{
		return false;
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FName> Referencers;
	Registry.GetReferencers(FName(TEXT("/Game/Mattekar/RuntimeContent/T_AcTerrainArrayDefault")), Referencers,
		UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);
	int32 Masters = 0;
	bool bSplat = false;
	for (const FName Package : Referencers)
	{
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPackageName(Package, Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetClassPath != UMaterial::StaticClass()->GetClassPathName())
			{
				continue;
			}
			const UMaterial* Material = Cast<UMaterial>(Asset.GetAsset());
			if (!TestNotNull(*Asset.GetObjectPathString(), Material))
			{
				continue;
			}
			++Masters;
			bSplat |= Asset.AssetName == TEXT("M_AcTerrainSplat");
			const FString Name = Asset.AssetName.ToString();
			const UMaterialExpressionCustom* Snow = nullptr;
			const UMaterialExpressionCustom* Water = nullptr;
			for (const TObjectPtr<UMaterialExpression>& Expression : Material->GetExpressions())
			{
				if (const UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(Expression))
				{
					if (Custom->Description == SnowDescription)
					{
						Snow = Custom;
					}
					else if (Custom->Description.Contains(TEXT("wet bank rim")))
					{
						Water = Custom;
					}
				}
			}
			if (!TestNotNull(Name + TEXT(" carries settled snow"), Snow))
			{
				continue;
			}
			const FCustomInput* WinterInput = Snow->Inputs.FindByPredicate(
				[](const FCustomInput& Input) { return Input.InputName == TEXT("Winter"); });
			const UMaterialExpressionCollectionParameter* Driver = WinterInput
				? Cast<UMaterialExpressionCollectionParameter>(WinterInput->Input.Expression) : nullptr;
			TestTrue(Name + TEXT(" reads MPC_AcWorld.SeasonWinter"), Driver && Driver->Collection == WorldCollection &&
				Driver->ParameterName == TEXT("SeasonWinter"));
			auto FindInput = [](const UMaterialExpressionCustom* Node, const TCHAR* InputName)
			{
				return Node ? Node->Inputs.FindByPredicate(
					[InputName](const FCustomInput& Input) { return Input.InputName == InputName; }) : nullptr;
			};
			// #7941: the snow reaches Classic water through the tracks node, which presses the ADR 0016
			// compaction channel into the cover.
			const FCustomInput* Ground = FindInput(Water, TEXT("A"));
			const UMaterialExpressionCustom* Tracks = Ground
				? Cast<UMaterialExpressionCustom>(Ground->Input.Expression) : nullptr;
			const FCustomInput* TrackColor = FindInput(Tracks, TEXT("Color"));
			const FCustomInput* TrackCompaction = FindInput(Tracks, TEXT("Compaction"));
			TestTrue(Name + TEXT(": the snow feeds Classic water through its tracks"),
				TrackColor && TrackColor->Input.Expression == Snow && TrackCompaction &&
				TrackCompaction->Input.Expression != nullptr);
		}
	}
	TestTrue(TEXT("the streamed splat is among the terrain masters"), bSplat);
	TestTrue(TEXT("the regional copies were found too"), Masters > 1);
	return true;
}
#endif // WITH_EDITORONLY_DATA

#endif // WITH_DEV_AUTOMATION_TESTS
