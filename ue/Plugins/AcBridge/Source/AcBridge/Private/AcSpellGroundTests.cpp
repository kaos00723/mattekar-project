#include "AcSpellGroundDomain.h"

#include "AcEnvironmentSpatialService.h"
#include "AcSpellWakeFlights.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellGroundMarkTest, "Mattekar.Seasons.SpellGround.Mark",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellGroundMarkTest::RunTest(const FString& Parameters)
{
	FAcEnvironmentSpatialSampleV1 Snow;
	Snow.bTerrainHeightValid = true;
	Snow.TerrainHeightAbsoluteCm = 1000.0f;
	Snow.SkyExposure = 1.0f;
	Snow.VisibleSnowCover = 0.9f;
	AcSpellGround::FMark Mark;
	TestTrue(TEXT("a strike on open snow marks it"), AcSpellGround::FindMark(Snow, 1000.0, Mark));
	TestEqual(TEXT("at the ground"), Mark.GroundZ, 1000.0f);
	TestEqual(TEXT("with its cover"), Mark.Cover, 0.9f);
	TestTrue(TEXT("a strike on a creature's chest reaches the snow below"), AcSpellGround::FindMark(Snow, 1120.0, Mark));
	TestFalse(TEXT("an airburst does not"), AcSpellGround::FindMark(Snow, 1000.0 + AcSpellGround::MaxStrikeHeightCm + 1.0, Mark));
	TestFalse(TEXT("nor a strike in a cellar below"), AcSpellGround::FindMark(Snow, 800.0, Mark));
	FAcEnvironmentSpatialSampleV1 Roofed = Snow;
	Roofed.SkyExposure = 0.2f;
	TestFalse(TEXT("nor one under a roof"), AcSpellGround::FindMark(Roofed, 1000.0, Mark));
	FAcEnvironmentSpatialSampleV1 Bare = Snow;
	Bare.VisibleSnowCover = 0.1f;
	TestFalse(TEXT("nor bare ground (a road, a protected desert)"), AcSpellGround::FindMark(Bare, 1000.0, Mark));
	FAcEnvironmentSpatialSampleV1 Unloaded = Snow;
	Unloaded.bTerrainHeightValid = false;
	TestFalse(TEXT("nor ground not streamed in"), AcSpellGround::FindMark(Unloaded, 1000.0, Mark));

	// Spring and Autumn open-ground tests: respect sky exposure, height bounds and season protections.
	float GroundZ = 0.0f;
	TestTrue(TEXT("Spring canopy strike reaches open ground"),
		AcSpellGround::FindOpenGround(Bare, 1450.0, AcSpellGround::MaxSpringStrikeHeightCm, false, GroundZ));
	TestEqual(TEXT("returns traced ground height"), GroundZ, 1000.0f);
	TestFalse(TEXT("season-protected landblocks stay quiet"),
		AcSpellGround::FindOpenGround(Bare, 1100.0, AcSpellGround::MaxStrikeHeightCm, true, GroundZ));
	TestFalse(TEXT("indoor roofed strikes stay quiet"),
		AcSpellGround::FindOpenGround(Roofed, 1100.0, AcSpellGround::MaxStrikeHeightCm, false, GroundZ));
	TestFalse(TEXT("cellar strikes stay quiet"),
		AcSpellGround::FindOpenGround(Bare, 800.0, AcSpellGround::MaxStrikeHeightCm, false, GroundZ));
	TestTrue(TEXT("blunt and slash count as force/wind spells"),
		AcSpellGround::IsForceOrWindElement(TEXT("blunt")) && AcSpellGround::IsForceOrWindElement(TEXT("slash")) &&
		AcSpellGround::IsForceOrWindElement(TEXT("force")) && AcSpellGround::IsForceOrWindElement(TEXT("wind")));
	TestFalse(TEXT("fire and frost are not force/wind spells"),
		AcSpellGround::IsForceOrWindElement(TEXT("fire")) || AcSpellGround::IsForceOrWindElement(TEXT("frost")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellGroundPressTest, "Mattekar.Seasons.SpellGround.Press",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellGroundPressTest::RunTest(const FString& Parameters)
{
	// Impact press envelope: snappy crush starting on frame 0, brief hold, smooth spring-back, zero outside lifetime.
	TestEqual(TEXT("negative age is inert"), AcSpellGround::PressEnvelope(-0.1), 0.0f);
	TestTrue(TEXT("impact frame starts pressing immediately"), AcSpellGround::PressEnvelope(0.0) > 0.3f);
	TestTrue(TEXT("mid-crush is rising"), AcSpellGround::PressEnvelope(0.04) > 0.6f &&
		AcSpellGround::PressEnvelope(0.04) < 0.8f);
	TestEqual(TEXT("hold is full"), AcSpellGround::PressEnvelope(0.5), 1.0f);
	TestTrue(TEXT("recovery eases smoothly"), AcSpellGround::PressEnvelope(2.5) > 0.2f &&
		AcSpellGround::PressEnvelope(2.5) < 0.8f);
	TestEqual(TEXT("expired press is inert"), AcSpellGround::PressEnvelope(AcSpellGround::PressLifeSeconds), 0.0f);

	UAcSpellGroundDomain* Domain = NewObject<UAcSpellGroundDomain>();
	// Same-frame refresh right after PressGrass must keep the new stamp alive (regression check).
	Domain->PressGrass(FVector(50.0, 0.0, 0.0), FVector::ForwardVector, 1.0f, 9.0);
	Domain->RefreshGrassPresses(FVector::ZeroVector, 9.0, 1.0f, true);
	TestEqual(TEXT("same-frame refresh retains new press"), Domain->GrassStamps.Num(), 1);
	Domain->RefreshGrassPresses(FVector::ZeroVector, 9.2, 1.0f, true);
	TestEqual(TEXT("press reaches full strength after crush ramp"), Domain->GrassStamps[0].Strength01, 1.0f);

	for (int32 Index = 0; Index < UAcSpellGroundDomain::PressCount + 4; ++Index)
	{
		Domain->PressGrass(FVector(Index * 100.0, 0.0, 0.0), FVector::ForwardVector, 1.0f, 10.0 + Index * 0.1);
	}
	Domain->RefreshGrassPresses(FVector::ZeroVector, 11.0, 1.0f, true);
	TestEqual(TEXT("press pool stays capped"), Domain->GrassStamps.Num(), UAcSpellGroundDomain::PressCount);

	// Spare slots only: live contacts and dropped objects keep their slots.
	TArray<FAcBiomeRestingPressV1::FStamp> Stamps;
	Stamps.SetNum(FAcBiomeRestingPressV1::MaxShaderStamps - 2);
	Stamps.Last().bCharacter = true;
	const int32 LastLive = Stamps.Num() - 1;
	Domain->AddGrassPresses(Stamps);
	TestEqual(TEXT("fills only spare slots"), Stamps.Num(), FAcBiomeRestingPressV1::MaxShaderStamps);
	TestTrue(TEXT("preserves existing live contact"), Stamps[LastLive].bCharacter);

	// Reduced environmental motion clears active tuft presses immediately.
	Domain->RefreshGrassPresses(FVector::ZeroVector, 11.1, 1.0f, false);
	TestTrue(TEXT("reduced motion clears tuft presses"), Domain->GrassStamps.IsEmpty());

	// Decal pool reuses the oldest slot in a crowded volley.
	for (int32 Index = 0; Index < UAcSpellGroundDomain::FrostCount + 3; ++Index)
	{
		UAcSpellGroundDomain::StampDecal(Domain->Frosts, FVector(Index * 50.0, 0.0, 0.0), 1.0f, 115.0f,
			20.0 + Index * 0.2);
	}
	double Oldest = 1e9;
	for (const UAcSpellGroundDomain::FRing& Frost : Domain->Frosts)
	{
		Oldest = FMath::Min(Oldest, Frost.StartSeconds);
	}
	TestTrue(TEXT("oldest frost bloom was evicted first"), Oldest >= 20.6 - 1e-4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellGroundScourTest, "Mattekar.Seasons.SpellGround.Scour",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellGroundScourTest::RunTest(const FString& Parameters)
{
	// Even chest-height paths respond to a slope under the caster.
	const float ChestHeight = AcSpellGround::TravelHeightFactor(150.0);
	const float MidHeight = AcSpellGround::TravelHeightFactor(245.0);
	TestTrue(TEXT("chest height clears less than a skimming bolt"), ChestHeight > 0.75f &&
		ChestHeight < AcSpellGround::TravelHeightFactor(45.0));
	TestTrue(TEXT("mid-height bolt fades partway"), MidHeight > 0.25f && MidHeight < 0.75f);
	TestEqual(TEXT("above max travel height bolt leaves snow alone"), AcSpellGround::TravelHeightFactor(335.0), 0.0f);
	TestEqual(TEXT("cellar height leaves snow alone"), AcSpellGround::TravelHeightFactor(-100.0), 0.0f);

	// Wake-table scaling: force/wind (blunt) clears wider and stronger than a war bolt (fire), wider than lightning.
	const AcSpellGround::FScourMetrics LightTrack = AcSpellGround::ComputeTrackMetrics(1.2f, 180.0f, 0.3f, 1.0f);
	const AcSpellGround::FScourMetrics FireTrack = AcSpellGround::ComputeTrackMetrics(1.6f, 220.0f, 0.4f, 1.0f);
	const AcSpellGround::FScourMetrics ForceTrack = AcSpellGround::ComputeTrackMetrics(3.0f, 400.0f, 0.7f, 1.0f);
	TestTrue(TEXT("fire track wider and stronger than lightning"),
		FireTrack.RadiusCm > LightTrack.RadiusCm && FireTrack.Strength > LightTrack.Strength);
	TestTrue(TEXT("force/wind track clears the most"),
		ForceTrack.RadiusCm > FireTrack.RadiusCm && ForceTrack.Strength >= FireTrack.Strength);

	const AcSpellGround::FScourMetrics FireCrater = AcSpellGround::ComputeCraterMetrics(1.6f, 220.0f, 0.4f);
	const AcSpellGround::FScourMetrics ForceCrater = AcSpellGround::ComputeCraterMetrics(3.0f, 400.0f, 0.7f);
	TestTrue(TEXT("crater wider than its bolt track"), FireCrater.RadiusCm > FireTrack.RadiusCm);
	TestTrue(TEXT("force/blast crater wider than war bolt"), ForceCrater.RadiusCm > FireCrater.RadiusCm);

	// Buff/heal cast windup and aura scour are scaled weaker than war magic launch surges.
	const AcSpellGround::FScourMetrics BuffWindup = AcSpellGround::ComputeCastRingMetrics(0.6f, 1.1f, 450.0f);
	const AcSpellGround::FScourMetrics WarSurge = AcSpellGround::ComputeWarCastRingMetrics(1.6f, 220.0f);
	const AcSpellGround::FScourMetrics HealAura = AcSpellGround::ComputeAuraScourMetrics(0.75f, false);
	TestTrue(TEXT("buff/heal cast ring is weaker and narrower than war launch surge"),
		BuffWindup.RadiusCm > 100.0f && BuffWindup.RadiusCm < WarSurge.RadiusCm &&
		BuffWindup.Strength < WarSurge.Strength);
	TestTrue(TEXT("heal aura clears gently but weaker than war"),
		HealAura.RadiusCm > 100.0f && HealAura.RadiusCm < WarSurge.RadiusCm &&
		HealAura.Strength < WarSurge.Strength);

	// Multi-projectile launch cluster classification: Ring (360-deg outward) vs Blast/Wall (forward fan/line).
	const FVector Origin(100000.0, -50000.0, 0.0);
	TArray<AcSpellGround::FLaunchClusterSample> RingSamples;
	for (int32 I = 0; I < 8; ++I)
	{
		const float Angle = I * (UE_TWO_PI / 8.0f);
		RingSamples.Add({Origin + FVector(FMath::Cos(Angle) * 60.0, FMath::Sin(Angle) * 60.0, 100.0),
			FVector2D(FMath::Cos(Angle), FMath::Sin(Angle))});
	}
	const AcSpellGround::FLaunchClusterResult RingResult = AcSpellGround::ClassifyLaunchCluster(RingSamples);
	TestTrue(TEXT("radial launches classify as a Ring"),
		RingResult.Shape == AcSpellGround::ELaunchClusterShape::Ring && RingResult.Count == 8);

	TArray<AcSpellGround::FLaunchClusterSample> WallSamples;
	for (int32 I = -2; I <= 2; ++I)
	{
		WallSamples.Add({Origin + FVector(0.0, I * 80.0, 100.0), FVector2D(1.0, 0.0)});
	}
	const AcSpellGround::FLaunchClusterResult WallResult = AcSpellGround::ClassifyLaunchCluster(WallSamples);
	TestTrue(TEXT("parallel forward launches classify as BlastOrWall with lateral span"),
		WallResult.Shape == AcSpellGround::ELaunchClusterShape::BlastOrWall &&
		FVector::Dist2D(WallResult.SpanStartAbsoluteCm, WallResult.SpanEndAbsoluteCm) > 250.0);

	// Blast ease-out curve starts fast (cubic ease-out) and reaches 1 at ExpandSeconds.
	TestEqual(TEXT("blast starts at 0"), AcSpellScour::BlastEaseOut(0.0, 0.25), 0.0f);
	TestTrue(TEXT("blast ease-out reaches over 80% by halfway"),
		AcSpellScour::BlastEaseOut(0.125, 0.25) > 0.80f && AcSpellScour::BlastEaseOut(0.125, 0.25) < 0.95f);
	TestEqual(TEXT("blast reaches 1 at end"), AcSpellScour::BlastEaseOut(0.25, 0.25), 1.0f);

	// Rim packing round-trips RingInnerRatio and RimStrength cleanly through SlotB.w.
	const float PackedW = AcSpellScourPackW(0.30f, 0.85f);
	TestTrue(TEXT("unpacked ring inner ratio matches"), FMath::IsNearlyEqual(AcSpellScourUnpackInner(PackedW), 0.30f, 0.01f));
	TestTrue(TEXT("unpacked rim strength matches"), FMath::IsNearlyEqual(AcSpellScourUnpackRim(PackedW), 0.85f, 0.01f));

	// Refill envelope holds strongly at first and heals to 0 by end of life.
	TestEqual(TEXT("fresh scour is full"), AcSpellScour::RefillEnvelope(0.0, 40.0), 1.0f);
	TestEqual(TEXT("holds during initial quarter"), AcSpellScour::RefillEnvelope(8.0, 40.0), 1.0f);
	const float HalfHealed = AcSpellScour::RefillEnvelope(25.0, 40.0);
	TestTrue(TEXT("refills smoothly mid-life"), HalfHealed > 0.25f && HalfHealed < 0.75f);
	TestEqual(TEXT("fully refilled at expiry"), AcSpellScour::RefillEnvelope(40.0, 40.0), 0.0f);

	UAcSpellGroundDomain* Domain = NewObject<UAcSpellGroundDomain>();

	// Coalescing: 3 stages of one caster's windup reuse 1 ring slot and expand smoothly over time.
	Domain->StampCastRingScour(42ull, Origin + FVector(0.0, 0.0, 100.0), 160.0f, 0.60f, 10.0);
	Domain->PublishScour(nullptr, Origin, 10.02, 0.02f, 1.0f);
	const float EarlyRadius = Domain->PublishedScour.Slots.Num() == 1 ? Domain->PublishedScour.Slots[0].RadiusCm : 0.0f;
	Domain->StampCastRingScour(42ull, Origin + FVector(10.0, 0.0, 100.0), 220.0f, 0.80f, 10.15);
	Domain->StampCastRingScour(42ull, Origin + FVector(15.0, 0.0, 100.0), 290.0f, 0.96f, 10.30);
	for (int32 Step = 1; Step <= 20; ++Step)
	{
		Domain->PublishScour(nullptr, Origin, 10.30 + Step * 0.03, 0.03f, 1.0f);
	}
	TestEqual(TEXT("cast windup stages coalesce into one slot"), Domain->PublishedScour.Slots.Num(), 1);
	TestTrue(TEXT("cast ring expands continuously from narrow start"),
		EarlyRadius > 0.0f && EarlyRadius < 120.0f && Domain->PublishedScour.Slots[0].RadiusCm > 260.0f);
	// Sample around the ring instead of assuming a fixed point lands in a streak.
	float RingMid = 0.0f;
	float OuterRim = 0.0f;
	const FVector Center(15.0, 0.0, 100.0);
	for (int32 Index = 0; Index < 24; ++Index)
	{
		const double Angle = UE_TWO_PI * Index / 24.0;
		const FVector Axis(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
		RingMid += AcSpellScour::Evaluate(Domain->PublishedScour, Center + Axis * 115.0, Origin) / 24.0f;
		float Scour = 0.0f;
		float Rim = 0.0f;
		AcSpellScour::EvaluateWithRim(Domain->PublishedScour, Center + Axis * 245.0, Origin, Scour, Rim);
		if (Scour < 0.25f)
		{
			OuterRim = FMath::Max(OuterRim, Rim);
		}
	}
	const float RingCenter = AcSpellScour::Evaluate(Domain->PublishedScour, FVector(15.0, 0.0, 100.0), Origin);
	const float RingHigh = AcSpellScour::Evaluate(Domain->PublishedScour, FVector(140.0, 0.0, 600.0), Origin);
	TestTrue(TEXT("cast clears most of the ring around the caster"), RingMid > 0.5f);
	TestTrue(TEXT("cast ring keeps a lighter eye under the caster"), RingCenter < RingMid);
	TestTrue(TEXT("cast ring builds a displaced snow rim outside its clearing edge"), OuterRim > 0.05f);
	TestEqual(TEXT("cast ring does not scour a roof 5 m above"), RingHigh, 0.0f);

	// Straight flight steps within one segment coalesce into one capsule slot; a sharp turn starts another.
	Domain->Clear(nullptr);
	Domain->StampTrackScour(77u, Origin + FVector(0.0, 0.0, 100.0), Origin + FVector(140.0, 0.0, 100.0), 110.0f, 0.90f, 20.0);
	Domain->StampTrackScour(77u, Origin + FVector(140.0, 0.0, 100.0), Origin + FVector(280.0, 0.0, 100.0), 110.0f, 0.90f, 20.08);
	Domain->StampTrackScour(77u, Origin + FVector(280.0, 0.0, 100.0), Origin + FVector(280.0, 220.0, 100.0), 110.0f, 0.90f, 20.16);
	Domain->PublishScour(nullptr, Origin, 20.40, 0.0f, 1.0f);
	TestEqual(TEXT("straight steps coalesce and a turn starts a second capsule"), Domain->PublishedScour.Slots.Num(), 2);
	TestTrue(TEXT("along the track is strongly scoured"),
		AcSpellScour::Evaluate(Domain->PublishedScour, FVector(160.0, 0.0, 100.0), Origin) > 0.75f);
	TestEqual(TEXT("far beside the track is untouched"),
		AcSpellScour::Evaluate(Domain->PublishedScour, FVector(160.0, 400.0, 100.0), Origin), 0.0f);

	// The same distance off the line crosses both exposed ground and pockets of cover.
	float Least = 1.0f;
	float Most = 0.0f;
	for (int32 X = 0; X <= 280; X += 5)
	{
		for (const double Side : {-60.0, 60.0})
		{
			const float Clearing = AcSpellScour::Evaluate(Domain->PublishedScour, FVector(X, Side, 100.0), Origin);
			Least = FMath::Min(Least, Clearing);
			Most = FMath::Max(Most, Clearing);
		}
	}
	TestTrue(TEXT("a straight low track retains irregular clumps inside the edge"), Least < 0.25f && Most > 0.8f);

	// A climbing projectile should not leave a full-strength stripe up to the next slot boundary.
	Domain->Clear(nullptr);
	Domain->StampTrackScour(78u, Origin, Origin + FVector(80.0, 0.0, 0.0), 110.0f, 0.9f, 22.0);
	Domain->StampTrackScour(78u, Origin + FVector(80.0, 0.0, 0.0), Origin + FVector(400.0, 0.0, 0.0),
		90.0f, 0.12f, 22.1);
	Domain->PublishScour(nullptr, Origin, 22.5, 0.0f, 1.0f);
	const float Low = AcSpellScour::Evaluate(Domain->PublishedScour, FVector::ZeroVector, Origin);
	const float High = AcSpellScour::Evaluate(Domain->PublishedScour, FVector(400.0, 0.0, 0.0), Origin);
	TestTrue(TEXT("a climb weakens the core within one capsule"), Low > 0.9f && High < 0.3f);

	// Pool hard cap under a crowded volley (32 craters -> capped at MaxSlots on High, LowTierScourCount on Low).
	Domain->Clear(nullptr);
	for (int32 Index = 0; Index < AcSpellScour::MaxSlots + 16; ++Index)
	{
		Domain->StampCraterScour(Origin + FVector(Index * 180.0, 0.0, 100.0), 170.0f, 0.95f, 30.0 + Index * 0.1);
	}
	Domain->PublishScour(nullptr, Origin, 34.0, 0.03f, 1.0f, UAcSpellGroundDomain::ScourCount);
	TestEqual(TEXT("crowded volley stays hard-capped at MaxSlots on High"),
		Domain->PublishedScour.Slots.Num(), AcSpellScour::MaxSlots);
	Domain->PublishScour(nullptr, Origin, 34.0, 0.03f, 1.0f, UAcSpellGroundDomain::LowTierScourCount);
	TestEqual(TEXT("Low tier caps active scour slots at LowTierScourCount"),
		Domain->PublishedScour.Slots.Num(), UAcSpellGroundDomain::LowTierScourCount);

	// Refill heals all stamps completely once their lifetime passes; Default (SeasonWeight 0) clears immediately.
	Domain->PublishScour(nullptr, Origin, 34.0, 0.03f, 0.0f);
	TestEqual(TEXT("Default/Original View publishes zero scour"), Domain->PublishedScour.Slots.Num(), 0);
	Domain->PublishScour(nullptr, Origin, 34.0 + AcSpellGround::CraterLifeSeconds + 5.0, 0.03f, 1.0f);
	TestEqual(TEXT("all craters refill completely after lifetime"), Domain->PublishedScour.Slots.Num(), 0);

	// Active flight step emission from FAcSpellWakeFlights::Observe.
	FAcSpellWakeFlights Flights;
	FAcSpellWakeFlights::FStep Step;
	const FAcSpellWake Fire{1.6f, 220.0f, 0.4f, TEXT("fire")};
	TestFalse(TEXT("first observation is not a flight step"),
		Flights.Observe(99u, Origin + FVector(0.0, 0.0, 100.0), 1.0, Fire, &Step));
	TestFalse(TEXT("stationary missile emits no step"),
		Flights.Observe(99u, Origin + FVector(0.2, 0.0, 100.0), 1.1, Fire, &Step));
	TestTrue(TEXT("moving bolt emits a flight step"),
		Flights.Observe(99u, Origin + FVector(200.0, 0.0, 100.0), 1.2, Fire, &Step));
	TestTrue(TEXT("step captures start, end and unit direction"),
		Step.StartAbsoluteCm.Equals(Origin + FVector(0.0, 0.0, 100.0), 0.1) &&
		Step.EndAbsoluteCm.Equals(Origin + FVector(200.0, 0.0, 100.0), 0.1) &&
		Step.Direction.Equals(FVector(1.0, 0.0, 0.0), 0.001));

	// Ring area blasts coalesce into one wide clearing and war launch surges upgrade an active cast ring.
	Domain->Clear(nullptr);
	Domain->StampCastRingScour(101ull, Origin + FVector(0.0, 0.0, 100.0), 150.0f, 0.55f, 40.0);
	Domain->SurgeCastRingForLaunch(Origin + FVector(40.0, 0.0, 100.0), 1.6f, 220.0f, 1.0f, 40.2,
		UAcSpellGroundDomain::ScourCount, true, false, FVector::ForwardVector);
	for (int32 StepIdx = 1; StepIdx <= 20; ++StepIdx)
	{
		Domain->PublishScour(nullptr, Origin, 40.2 + StepIdx * 0.03, 0.03f, 1.0f);
	}
	TestEqual(TEXT("war launch surge upgrades existing cast ring in place"), Domain->PublishedScour.Slots.Num(), 1);
	TestTrue(TEXT("war launch surge expands cast ring past gentle buff radius"),
		Domain->PublishedScour.Slots[0].RadiusCm > 250.0f);

	TestTrue(TEXT("first ring blast allocates an AreaBlast slot"),
		Domain->StampAreaBlastScour(Origin, Origin, 460.0f, 0.95f, 41.0, UAcSpellGroundDomain::ScourCount));
	TestFalse(TEXT("subsequent bolts in the same ring coalesce into the same AreaBlast"),
		Domain->StampAreaBlastScour(Origin + FVector(20.0, 0.0, 0.0), Origin + FVector(20.0, 0.0, 0.0),
			460.0f, 0.95f, 41.05, UAcSpellGroundDomain::ScourCount));
	return true;
}
#endif
