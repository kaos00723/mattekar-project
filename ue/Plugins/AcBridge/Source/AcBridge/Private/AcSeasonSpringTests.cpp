// #8024: Spring beside Winter -- the one-season-at-a-time handoff, and Spring's weather isolation (Default and
// Spring share the climate, shelter and snow history exactly).

#include "AcSeasonDomain.h"
#include "AcSurfaceResponseDomain.h"
#include "Util/AcConsoleVariableOverride.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

/** Holtburg: covered grassland in Winter. */
static constexpr uint32 SpringTestLandblock = 0xA9B4;

static FAcSeasonInputs SeasonChoice(EAcSeason Setting)
{
	FAcSeasonInputs Inputs;
	Inputs.Setting = Setting;
	Inputs.bAvailable = true;
	Inputs.bRemasteredWorldArt = true;
	return Inputs;
}

/** A domain that has settled on Start, then armed for live toggles as in a world. */
static UAcSeasonDomain* MakeArmedDomain(EAcSeason Start)
{
	UAcSeasonDomain* Domain = NewObject<UAcSeasonDomain>();
	Domain->PublishInputsForTesting(SeasonChoice(Start));
	Domain->ArmEaseForTesting();
	return Domain;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonHandoffTest,
	"Mattekar.Seasons.Domain.WinterSpringHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonHandoffTest::RunTest(const FString&)
{
	FAcConsoleVariableOverride EaseSeconds;
	if (!TestTrue(TEXT("ease time"), EaseSeconds.Apply(TEXT("ac.Seasons.EaseSeconds"), TEXT("4"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { EaseSeconds.Restore(); };

	UAcSeasonDomain* Domain = MakeArmedDomain(EAcSeason::Winter);
	TArray<EAcSeason> Broadcasts;
	bool bWeightedDefault = false;
	Domain->OnSeasonChanged().AddLambda([&Broadcasts, &bWeightedDefault, Domain](EAcSeason Season)
	{
		Broadcasts.Add(Season);
		bWeightedDefault |= Season == EAcSeason::Default &&
			(Domain->GetWinterWeight() != 0.0f || Domain->GetSpringWeight() != 0.0f);
	});
	TestEqual(TEXT("starts in full Winter"), Domain->GetWinterWeight(), 1.0f);
	TestEqual(TEXT("with no Spring"), Domain->GetSpringWeight(), 0.0f);

	// Winter -> Spring takes one toggle's time: Winter out over the first half, Spring in over the second.
	Domain->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
	TestEqual(TEXT("Winter's content stays while it fades"), Domain->GetEffectiveSeason(), EAcSeason::Winter);
	bool bOverlap = false;
	float LastSpring = 0.0f;
	// One step past the ease time, so summed float steps cannot leave it a hair short.
	for (int32 Step = 0; Step < 41; ++Step)
	{
		Domain->AdvanceEaseForTesting(0.1f);
		bOverlap |= Domain->GetWinterWeight() > 0.0f && Domain->GetSpringWeight() > 0.0f;
		if (Step == 9)
		{
			const float Winter = Domain->GetWinterWeight();
			TestTrue(TEXT("a quarter in, Winter is half faded"), Winter > 0.0f && Winter < 1.0f);
			TestEqual(TEXT("and Spring has not begun"), Domain->GetSpringWeight(), 0.0f);
		}
		if (Step >= 20)
		{
			TestTrue(TEXT("Spring only rises once Winter is gone"),
				Domain->GetSpringWeight() >= LastSpring && Domain->GetWinterWeight() == 0.0f);
			LastSpring = Domain->GetSpringWeight();
		}
	}
	TestFalse(TEXT("the two weights are never both nonzero"), bOverlap);
	TestEqual(TEXT("full Spring after one ease time"), Domain->GetSpringWeight(), 1.0f);
	TestEqual(TEXT("Spring is effective"), Domain->GetEffectiveSeason(), EAcSeason::Spring);
	const TArray<EAcSeason> ThroughDefault = {EAcSeason::Default, EAcSeason::Spring};
	TestEqual(TEXT("the content went through Default"), Broadcasts, ThroughDefault);
	TestFalse(TEXT("at zero weight"), bWeightedDefault);

	// Reversed mid-handoff: Spring falls back from where it was and Winter returns at the same pace.
	Broadcasts.Reset();
	Domain->PublishInputsForTesting(SeasonChoice(EAcSeason::Winter));
	Domain->AdvanceEaseForTesting(0.5f);
	const float Draining = Domain->GetSpringWeight();
	TestTrue(TEXT("Spring drains toward Winter"), Draining > 0.0f && Draining < 1.0f);
	Domain->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
	Domain->AdvanceEaseForTesting(0.1f);
	TestTrue(TEXT("turned back, Spring rises from where it was"),
		Domain->GetSpringWeight() > Draining && Domain->GetSpringWeight() < 1.0f);
	Domain->AdvanceEaseForTesting(0.45f);
	TestEqual(TEXT("and is back at full in about the time it spent draining"), Domain->GetSpringWeight(), 1.0f);
	TestTrue(TEXT("Spring never left the world"), Broadcasts.IsEmpty());

	// Turned off mid-handoff, the active weight simply drains at the single toggle's pace.
	Domain->PublishInputsForTesting(SeasonChoice(EAcSeason::Winter));
	Domain->AdvanceEaseForTesting(1.0f);
	const float HalfOut = Domain->GetSpringWeight();
	Domain->PublishInputsForTesting(SeasonChoice(EAcSeason::Default));
	TestEqual(TEXT("off targets Default"), Domain->GetTargetSeason(), EAcSeason::Default);
	Domain->AdvanceEaseForTesting(1.0f);
	TestTrue(TEXT("draining to Default is slower than the handoff's half"),
		Domain->GetSpringWeight() > 0.0f && Domain->GetSpringWeight() < HalfOut);
	Domain->AdvanceEaseForTesting(4.0f);
	TestEqual(TEXT("then Default, exactly"), Domain->GetEffectiveSeason(), EAcSeason::Default);
	TestEqual(TEXT("with no Spring"), Domain->GetSpringWeight(), 0.0f);
	TestEqual(TEXT("and no Winter"), Domain->GetWinterWeight(), 0.0f);

	// Original View mid-handoff snaps to Default at once, and leaving it restores the target at full.
	UAcSeasonDomain* Viewed = MakeArmedDomain(EAcSeason::Winter);
	Viewed->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
	Viewed->AdvanceEaseForTesting(1.0f);
	FAcSeasonInputs OriginalView = SeasonChoice(EAcSeason::Spring);
	OriginalView.bOriginalView = true;
	Viewed->PublishInputsForTesting(OriginalView);
	TestEqual(TEXT("Original View mid-handoff reads Default at once"), Viewed->GetEffectiveSeason(), EAcSeason::Default);
	TestTrue(TEXT("with both weights 0"), Viewed->GetWinterWeight() == 0.0f && Viewed->GetSpringWeight() == 0.0f);
	Viewed->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
	TestEqual(TEXT("leaving it restores full Spring at once"), Viewed->GetSpringWeight(), 1.0f);
	TestEqual(TEXT("with no Winter"), Viewed->GetWinterWeight(), 0.0f);

	// Out of a world (unarmed) a handoff completes at once, as at startup and world entry.
	UAcSeasonDomain* Startup = NewObject<UAcSeasonDomain>();
	Startup->PublishInputsForTesting(SeasonChoice(EAcSeason::Winter));
	Startup->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
	TestEqual(TEXT("an unarmed change is full Spring at once"), Startup->GetSpringWeight(), 1.0f);
	TestEqual(TEXT("and Winter is gone"), Startup->GetWinterWeight(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSeasonSpringWeatherIsolationTest,
	"Mattekar.Seasons.Spring.WeatherIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSeasonSpringWeatherIsolationTest::RunTest(const FString&)
{
	FAcConsoleVariableOverride Grade;
	if (!TestTrue(TEXT("seasonal light strength"), Grade.Apply(TEXT("ac.Seasons.Grade"), TEXT("1"))))
	{
		return false;
	}
	ON_SCOPE_EXIT { Grade.Restore(); };

	// Spring has daylight fill but never borrows Winter's grade, climate or cover.
	UAcSeasonDomain* Spring = MakeArmedDomain(EAcSeason::Spring);
	TestEqual(TEXT("Spring is effective"), Spring->GetEffectiveSeason(), EAcSeason::Spring);
	TestEqual(TEXT("Spring's snow climate is Default's"), Spring->GetSnowClimateSeason(), EAcSeason::Default);
	const FAcSeasonLightingOverlay Overlay = Spring->GetLightingOverlay();
	TestEqual(TEXT("Spring leaves the winter grade off"), Overlay.GradeStrength, 0.0f);
	TestTrue(TEXT("daylight through the canopy is cool and lifted"),
		Overlay.AmbientTint.B > Overlay.AmbientTint.R && Overlay.AmbientScale > 1.0f);
	TestTrue(TEXT("Spring leaves moonlight alone"),
		Overlay.AmbientTintNight == FLinearColor::White && Overlay.AmbientScaleNight == 1.0f);
	const FAcSeasonLightingOverlay Rain = Spring->GetLightingOverlay(1.0f);
	TestTrue(TEXT("rain softens the added blue daylight on wet grass"),
		Rain.AmbientTint.R > Overlay.AmbientTint.R && Rain.AmbientScale < Overlay.AmbientScale);
	TestTrue(TEXT("rain adds no grade or moonlight"),
		Rain.GradeStrength == 0.0f && Rain.AmbientTintNight == FLinearColor::White && Rain.AmbientScaleNight == 1.0f);
	Grade.Set(TEXT("0"));
	TestTrue(TEXT("zero strength leaves the sky light alone"), Spring->GetLightingOverlay().IsIdentity());
	Grade.Set(TEXT("1"));
	for (int32 Type = 0; Type < 256; ++Type)
	{
		if (Spring->IsSeasonalSnowClimate(static_cast<uint8>(Type), SpringTestLandblock) ||
			Spring->GetTerrainCoverAffinity(static_cast<uint8>(Type)) != 0.0f)
		{
			AddError(FString::Printf(TEXT("Spring gives terrain type %d snow climate or cover"), Type));
		}
	}

	// The same storm under Off and under a Spring toggled on and off mid-storm: the history sees no change at all.
	auto MakeSurface = [](UAcSeasonDomain& Season)
	{
		UAcSurfaceResponseDomain* Surface = NewObject<UAcSurfaceResponseDomain>();
		Surface->Season = &Season;
		Surface->SnowGateSeason = static_cast<uint8>(Season.GetSnowClimateSeason());
		UAcSurfaceResponseDomain::FAcStaticSnowHistory Placement;
		Placement.DepthM = 0.1f;
		Placement.FallIntegral = 10.0;
		Surface->StaticSnowHistory.Add(1, Placement);
		Surface->StaticSnowGateCache.Add(SpringTestLandblock, TArray<uint8>());
		Surface->bHaveSnowAnchor = true;
		// Every landblock's lazy cursor at the start, so a fence is kept rather than pruned at once.
		Surface->TerrainSnowDepthHistory.Init(0.0f, 65536);
		Surface->TerrainSnowHistoryTotalIntegral.Init(0.0, 65536);
		Surface->TerrainSnowHistoryFallIntegral.Init(0.0, 65536);
		Surface->TerrainSnowHistoryDryIntegral.Init(0.0, 65536);
		return Surface;
	};
	UAcSeasonDomain* OffSeason = MakeArmedDomain(EAcSeason::Default);
	UAcSeasonDomain* ToggledSeason = MakeArmedDomain(EAcSeason::Default);
	UAcSurfaceResponseDomain* Off = MakeSurface(*OffSeason);
	UAcSurfaceResponseDomain* Toggled = MakeSurface(*ToggledSeason);
	const uint32 StartRevision = ToggledSeason->GetSeasonRevision();
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		if (Frame == 10)
		{
			ToggledSeason->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
		}
		if (Frame == 60)
		{
			ToggledSeason->PublishInputsForTesting(SeasonChoice(EAcSeason::Default));
		}
		OffSeason->AdvanceEaseForTesting(0.1f);
		ToggledSeason->AdvanceEaseForTesting(0.1f);
		for (UAcSurfaceResponseDomain* Surface : {Off, Toggled})
		{
			Surface->TerrainSnowTotalIntegral += 0.1;
			Surface->TerrainSnowFallIntegral += 0.1;
			Surface->FenceSnowGateIfChanged(-1.0f);
		}
	}
	TestTrue(TEXT("Spring really came and went"), ToggledSeason->GetSeasonRevision() > StartRevision &&
		ToggledSeason->GetEffectiveSeason() == EAcSeason::Default);
	TestTrue(TEXT("no fence under Off"), Off->SeasonFences.IsEmpty());
	TestTrue(TEXT("no fence under the Spring toggle either"), Toggled->SeasonFences.IsEmpty());
	TestEqual(TEXT("the gates stay Default's"), Toggled->SnowGateSeason, Off->SnowGateSeason);
	TestEqual(TEXT("no cursor was rebased by Spring"), Toggled->StaticSnowHistory.FindChecked(1).FallIntegral,
		Off->StaticSnowHistory.FindChecked(1).FallIntegral);
	TestEqual(TEXT("and the depth is the same"), Toggled->StaticSnowHistory.FindChecked(1).DepthM,
		Off->StaticSnowHistory.FindChecked(1).DepthM);
	TestTrue(TEXT("the cached gate survives Spring"), Toggled->StaticSnowGateCache.Contains(SpringTestLandblock));
	TestTrue(TEXT("and the anchor"), Toggled->bHaveSnowAnchor);

	// Leaving Winter for Spring is a real gate change: fenced once, remembering Winter.
	UAcSeasonDomain* WinterSeason = MakeArmedDomain(EAcSeason::Winter);
	UAcSurfaceResponseDomain* Leaving = MakeSurface(*WinterSeason);
	Leaving->bHaveSnowAnchor = false;
	WinterSeason->PublishInputsForTesting(SeasonChoice(EAcSeason::Spring));
	for (int32 Frame = 0; Frame < 50; ++Frame)
	{
		WinterSeason->AdvanceEaseForTesting(0.1f);
		Leaving->TerrainSnowTotalIntegral += 0.1;
		Leaving->FenceSnowGateIfChanged(-1.0f);
	}
	TestEqual(TEXT("Spring is effective after the handoff"), WinterSeason->GetEffectiveSeason(), EAcSeason::Spring);
	if (TestEqual(TEXT("leaving Winter is fenced exactly once"), Leaving->SeasonFences.Num(), 1))
	{
		TestEqual(TEXT("the fence remembers Winter"), Leaving->SeasonFences[0].SeasonBefore,
			static_cast<uint8>(EAcSeason::Winter));
	}
	TestEqual(TEXT("the gates are Default's"), Leaving->SnowGateSeason, static_cast<uint8>(EAcSeason::Default));
	return true;
}

#endif
