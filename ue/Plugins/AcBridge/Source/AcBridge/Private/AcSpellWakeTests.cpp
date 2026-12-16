#include "AcSpellWakeDomain.h"
#include "AcSpellWakeFlights.h"
#include "AcSpellWakeTable.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellWakeTableTest, "AcBridge.SpellEffects.WakeTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellWakeTableTest::RunTest(const FString& Parameters)
{
	FAcSpellWakeTable Table;
	FString Error;
	TestTrue(TEXT("A table loads"), Table.LoadFromString(TEXT(R"({"schema": "mattekar.spell-wakes.v1",
		"elements": {"blunt": {"strength": 1.0, "reach_cm": 400, "spread": 0.7},
			"fire": {"strength": 0.35, "reach_cm": 220, "spread": 0.4}},
		"projectiles": {"1634": "blunt", "1499": "fire"}})"), Error));
	const FAcSpellWake* Shock = Table.Find(1634);
	TestTrue(TEXT("A projectile takes its element's wake"),
		Shock && Shock->Strength == 1.0f && Shock->ReachCm == 400.0f && Shock->Spread == 0.7f);
	TestNull(TEXT("Anything else leaves none"), Table.Find(1));
	TestEqual(TEXT("Default fallback element is magic"), Table.GetFallbackWake().Element, FName(TEXT("magic")));
	TestTrue(TEXT("Default fallback wake is active"), Table.GetFallbackWake().Strength > 0.0f &&
		Table.GetFallbackWake().ReachCm >= 100.0f);
	TestTrue(TEXT("A table with a tuned magic element updates the fallback wake"), Table.LoadFromString(TEXT(R"({
		"schema": "mattekar.spell-wakes.v1",
		"elements": {"magic": {"strength": 1.8, "reach_cm": 240, "spread": 0.45}},
		"projectiles": {"72682": "magic"}})"), Error));
	TestEqual(TEXT("Custom magic fallback strength applies"), Table.GetFallbackWake().Strength, 1.8f);
	bool bHarmful = false;
	TestTrue(TEXT("AttribUpRed is a helpful spell aura"), UAcSpellWakeDomain::IsSpellAuraScriptType(6u, bHarmful) && !bHarmful);
	TestTrue(TEXT("AttribDownRed is a harmful spell aura"), UAcSpellWakeDomain::IsSpellAuraScriptType(7u, bHarmful) && bHarmful);
	TestTrue(TEXT("HealthUpRed is a helpful spell aura"), UAcSpellWakeDomain::IsSpellAuraScriptType(31u, bHarmful) && !bHarmful);
	TestTrue(TEXT("HealthDownVoid is a harmful spell aura"), UAcSpellWakeDomain::IsSpellAuraScriptType(167u, bHarmful) && bHarmful);
	TestFalse(TEXT("Launch is not an aura script"), UAcSpellWakeDomain::IsSpellAuraScriptType(4u, bHarmful));
	TestFalse(TEXT("Fizzle is not an aura script"), UAcSpellWakeDomain::IsSpellAuraScriptType(81u, bHarmful));
	TestFalse(TEXT("Splatter is not an aura script"), UAcSpellWakeDomain::IsSpellAuraScriptType(91u, bHarmful));
	TestFalse(TEXT("A projectile of an untuned element is refused"), Table.LoadFromString(TEXT(R"({
		"schema": "mattekar.spell-wakes.v1", "elements": {}, "projectiles": {"1634": "blunt"}})"), Error));
	TestEqual(TEXT("A refused table is empty"), Table.Num(), 0);
	TestFalse(TEXT("A wake out of range is refused"), Table.LoadFromString(TEXT(R"({
		"schema": "mattekar.spell-wakes.v1", "elements": {"blunt": {"strength": 1, "reach_cm": 400, "spread": 2}},
		"projectiles": {}})"), Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellWakeFlightsTest, "AcBridge.SpellEffects.WakeFlights",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcSpellWakeFlightsTest::RunTest(const FString& Parameters)
{
	const FAcSpellWake Wake{1.0f, 400.0f, 0.5f};
	const FVector Origin(100000.0, 0.0, 0.0);
	FAcSpellWakeFlights Flights;
	AcWindWake::FState State;

	// A bolt flies +X at 14 m/s for a second, sampled at 60 Hz.
	double Now = 10.0;
	for (int32 Frame = 0; Frame <= 60; ++Frame, Now += 1.0 / 60.0)
	{
		Flights.Observe(7, Origin + FVector(1400.0 * Frame / 60.0, 0.0, 100.0), Now, Wake);
		Flights.Build(Now, Origin, 1.0f, State);
	}
	Now -= 1.0 / 60.0;
	TestEqual(TEXT("A straight flight is one wake"), State.Slots.Num(), 1);
	if (State.Slots.Num() == 1)
	{
		const AcWindWake::FSlot& Slot = State.Slots[0];
		TestTrue(TEXT("It runs from the launch to the bolt, in world cm"),
			Slot.Start.Equals(FVector(0.0, 0.0, 100.0), 0.1) && Slot.End.Equals(FVector(1400.0, 0.0, 100.0), 0.1));
		TestTrue(TEXT("Its ends carry their ages"),
			FMath::IsNearlyEqual(Slot.StartAge, 1.0f, 0.001f) && FMath::IsNearlyEqual(Slot.EndAge, 0.0f, 0.001f));
		TestTrue(TEXT("It reaches the grass along the path"), State.BoundsRadius > 700.0f);
	}

	// It turns: the flight goes on in a second wake from where it turned.
	for (int32 Frame = 1; Frame <= 30; ++Frame)
	{
		Flights.Observe(7, Origin + FVector(1400.0, 700.0 * Frame / 30.0, 100.0), Now + Frame / 60.0, Wake);
		Flights.Build(Now + Frame / 60.0, Origin, 1.0f, State);
	}
	Now += 0.5;
	TestEqual(TEXT("A turn starts another wake"), State.Slots.Num(), 2);

	// It is gone (it missed and flew out of sight, or struck): its wake stays until the slowest plant has settled.
	Flights.Build(Now + 1.0, Origin, 1.0f, State);
	TestEqual(TEXT("A gone bolt's path keeps its wake"), State.Slots.Num(), 2);
	Flights.Build(Now + FAcSpellWakeFlights::LifetimeSeconds + 0.01, Origin, 1.0f, State);
	TestEqual(TEXT("Then it has rung down"), State.Slots.Num(), 0);
	TestTrue(TEXT("Nothing is left"), Flights.IsEmpty() && State.BoundsRadius == 0.0f);

	// A spent bolt that never moved leaves no wake; ac.SpellWakeScale 0 none at all.
	Flights.Observe(8, Origin, Now, Wake);
	Flights.Observe(8, Origin, Now + 0.5, Wake);
	Flights.Build(Now + 0.5, Origin, 1.0f, State);
	TestEqual(TEXT("A still missile stirs nothing"), State.Slots.Num(), 0);
	for (int32 Frame = 1; Frame <= 60; ++Frame)
	{
		Flights.Observe(9, Origin + FVector(2.0 * Frame, 0.0, 0.0), Now + Frame / 60.0, Wake);
	}
	Flights.Build(Now + 1.0, Origin, 1.0f, State);
	TestEqual(TEXT("Nor does one drifting slower than anything flies"), State.Slots.Num(), 0);
	// A Ring spell's projectiles expand slower than a bolt (~195 cm/s) and must still count as flying.
	for (int32 Frame = 1; Frame <= 30; ++Frame)
	{
		Flights.Observe(10, Origin + FVector(195.0 * Frame / 60.0, 0.0, 100.0), Now + Frame / 60.0, Wake);
	}
	Flights.Build(Now + 0.5, Origin, 1.0f, State);
	TestEqual(TEXT("A ring spell's slower outward expansion leaves a wake"), State.Slots.Num(), 1);
	Flights.Observe(8, Origin + FVector(500.0, 0.0, 0.0), Now + 0.6, Wake);
	Flights.Build(Now + 0.6, Origin, 0.0f, State);
	TestEqual(TEXT("Scaled to nothing, no wake"), State.Slots.Num(), 0);

	// A crowd of volleys keeps the newest wakes.
	Flights.Reset();
	for (uint32 Bolt = 0; Bolt < AcWindWake::MaxSlots + 4; ++Bolt)
	{
		const double Launched = 20.0 + Bolt * 0.1;
		Flights.Observe(100 + Bolt, Origin + FVector(0.0, 300.0 * Bolt, 100.0), Launched, Wake);
		Flights.Observe(100 + Bolt, Origin + FVector(500.0, 300.0 * Bolt, 100.0), Launched + 0.05, Wake);
	}
	Flights.Build(21.5, Origin, 1.0f, State);
	TestEqual(TEXT("At most the slots MPC_AcWeather carries"), State.Slots.Num(), AcWindWake::MaxSlots);
	TestTrue(TEXT("The newest first"), State.Slots.Num() > 0 && State.Slots[0].Start.Y > 300.0 * AcWindWake::MaxSlots);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellWakeImpactsTest, "AcBridge.SpellEffects.WakeImpacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Where a bolt's flight ends is where it struck (#8207): the season's ground marks read it with its element.
bool FAcSpellWakeImpactsTest::RunTest(const FString& Parameters)
{
	const FAcSpellWake Fire{0.35f, 220.0f, 0.4f, FName(TEXT("fire"))};
	const FVector Origin(100000.0, 0.0, 0.0);
	FAcSpellWakeFlights Flights;
	AcWindWake::FState State;
	TArray<FAcSpellWakeFlights::FEnded> Ended;

	double Now = 10.0;
	for (int32 Frame = 0; Frame <= 30; ++Frame, Now += 1.0 / 60.0)
	{
		Flights.Observe(7, Origin + FVector(0.0, 1400.0 * Frame / 60.0, 100.0), Now, Fire);
		Flights.Build(Now, Origin, 1.0f, State, &Ended);
	}
	TestEqual(TEXT("A bolt in flight has not struck"), Ended.Num(), 0);
	// A still missile (a spent one, or a spell that never flew) is seen too, and vanishes without having flown.
	Flights.Observe(8, Origin + FVector(-500.0, 0.0, 0.0), Now, Fire);
	Flights.Build(Now, Origin, 1.0f, State, &Ended);
	Flights.Observe(8, Origin + FVector(-500.0, 0.0, 0.0), Now + 0.1, Fire);
	Flights.Build(Now + 0.1, Origin, 1.0f, State, &Ended);
	Flights.Build(Now + 0.2, Origin, 1.0f, State, &Ended);
	TestEqual(TEXT("Both gone: one strike"), Ended.Num(), 1);
	if (Ended.Num() == 1)
	{
		TestTrue(TEXT("Where the bolt was last seen, in absolute cm"),
			Ended[0].AbsoluteCm.Equals(Origin + FVector(0.0, 700.0, 100.0), 0.1));
		TestTrue(TEXT("Along its flight"), Ended[0].Direction.Equals(FVector(0.0, 1.0, 0.0), 0.001));
		TestEqual(TEXT("With its element"), Ended[0].Wake.Element, FName(TEXT("fire")));
	}

	// Explicit EndFlight (on Explode script or NODRAW collision) emits impact immediately and prevents double-fire.
	Flights.Reset();
	Ended.Reset();
	Flights.Observe(21, Origin + FVector(0.0, 0.0, 100.0), 20.0, Fire);
	Flights.Observe(21, Origin + FVector(0.0, 300.0, 100.0), 20.1, Fire);
	FAcSpellWakeFlights::FEnded Immediate;
	const FVector HitPoint = Origin + FVector(0.0, 340.0, 100.0);
	TestTrue(TEXT("EndFlight emits impact on the hit frame"), Flights.EndFlight(21, &HitPoint, Immediate, true));
	TestEqual(TEXT("EndFlight preserves object id"), Immediate.ObjectId, 21u);
	TestTrue(TEXT("EndFlight snaps to hit position"), Immediate.AbsoluteCm.Equals(HitPoint, 0.1));
	Flights.Build(20.15, Origin, 1.0f, State, &Ended);
	TestEqual(TEXT("Ended flight does not double-fire in Build"), Ended.Num(), 0);

	// A flying projectile that suddenly stops advancing emits its impact after StallImpactSeconds without waiting for delete.
	Flights.Reset();
	Ended.Reset();
	Flights.Observe(22, Origin + FVector(0.0, 0.0, 100.0), 30.0, Fire);
	Flights.Observe(22, Origin + FVector(0.0, 200.0, 100.0), 30.05, Fire);
	Flights.Build(30.05, Origin, 1.0f, State, &Ended);
	TestEqual(TEXT("Still flying: no premature impact"), Ended.Num(), 0);
	Flights.Observe(22, Origin + FVector(0.0, 200.0, 100.0), 30.05 + FAcSpellWakeFlights::StallImpactSeconds + 0.01, Fire);
	Flights.Build(30.05 + FAcSpellWakeFlights::StallImpactSeconds + 0.01, Origin, 1.0f, State, &Ended);
	TestEqual(TEXT("Stalled after flight: impact fires promptly"), Ended.Num(), 1);

	// Projectile incarnation tracker: reused object IDs never inherit Launch tags or Impacted suppression.
	FAcSpellWakeProjectileTracker Tracker;
	Tracker.MarkLaunched(50u, 1u, 10.0);
	Tracker.ObserveFrameMissile(50u, 1u);
	TestTrue(TEXT("Spell missile carries its Launch tag"), Tracker.IsLaunched(50u, 1u));
	Tracker.MarkImpacted(50u, 1u, 10.5);
	TestTrue(TEXT("Same incarnation stays suppressed after impact"), Tracker.IsImpacted(50u, 1u));
	// New incarnation under the same object ID (serial 2): both Launch tag and Impacted suppression clear.
	TestFalse(TEXT("New incarnation is not suppressed by old impact"), Tracker.IsImpacted(50u, 2u));
	TestFalse(TEXT("New incarnation does not inherit old Launch tag"), Tracker.IsLaunched(50u, 2u));
	Tracker.ObserveFrameMissile(50u, 2u);
	TestFalse(TEXT("Serial change invalidated old Launch tag even for serial-less lookup"), Tracker.IsLaunched(50u, 0u));
	// Leaving the frame clears both Launch and Impacted so a later mundane arrow reusing the ID stays silent.
	Tracker.MarkLaunched(60u, 3u, 20.0);
	Tracker.ObserveFrameMissile(60u, 3u);
	Tracker.MarkImpacted(60u, 3u, 20.4);
	Tracker.Prune(20.5, TSet<uint32>{});
	TestFalse(TEXT("Leaving the frame clears Launch tag"), Tracker.IsLaunched(60u, 0u));
	TestFalse(TEXT("Leaving the frame clears Impacted suppression"), Tracker.IsImpacted(60u, 0u));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcSpellWindupBurstTest, "AcBridge.SpellEffects.WindupBursts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A casting windup blows outward from its orb: one burst a stage, however its emitters arrive, and afresh next windup.
bool FAcSpellWindupBurstTest::RunTest(const FString& Parameters)
{
	using FStage = FAcSpellWindupBursts::FStageEmitter;
	FAcSpellWindupBursts Bursts;
	const uint64 Caster = FAcSpellWindupBursts::CasterKey(5, 1);
	float Stage = -1.0f;
	double Now = 1.0;
	TArray<FStage> Seen{{10, 0.0f}};
	TestTrue(TEXT("The first stage bursts"), Bursts.Observe(Caster, Seen, true, Now, Stage) && Stage == 0.0f);
	TestFalse(TEXT("The same emitters again do not"), Bursts.Observe(Caster, Seen, true, Now += 0.1, Stage));
	Seen.Add({11, 0.0f});
	TestFalse(TEXT("Nor does a late emitter of the same stage"), Bursts.Observe(Caster, Seen, true, Now += 0.1, Stage));
	Seen.Add({12, 0.3f});
	TestTrue(TEXT("A higher stage bursts"), Bursts.Observe(Caster, Seen, true, Now += 0.1, Stage) && FMath::IsNearlyEqual(Stage, 0.3f));
	// Missing from the census a moment (it is not observed), then back with the same emitters.
	Now += 0.5;
	Bursts.Forget(Now);
	TestFalse(TEXT("A census gap does not send its stage again"), Bursts.Observe(Caster, Seen, true, Now, Stage));
	TestTrue(TEXT("Another caster bursts on its own"),
		Bursts.Observe(FAcSpellWindupBursts::CasterKey(6, 1), TArray<FStage>{{12, 0.3f}}, true, Now, Stage));
	TestTrue(TEXT("So does a new incarnation of the same object"),
		Bursts.Observe(FAcSpellWindupBursts::CasterKey(5, 2), TArray<FStage>{{3, 0.3f}}, true, Now, Stage));
	// The windup ends (its emitters gone), and the next begins at the stage the last one reached.
	TestFalse(TEXT("A caster with no windup sends nothing"), Bursts.Observe(Caster, {}, true, Now += 0.1, Stage));
	TestTrue(TEXT("The next windup bursts afresh"), Bursts.Observe(Caster, TArray<FStage>{{20, 0.3f}}, true, Now += 0.1, Stage));
	// Or begins lower while the last one's emitters still linger.
	TestTrue(TEXT("A windup starting lower bursts too"),
		Bursts.Observe(Caster, TArray<FStage>{{20, 0.3f}, {21, 0.0f}}, true, Now += 0.1, Stage) && Stage == 0.0f);
	// Or at the same stage the last one reached, its emitter still lingering: the cast gesture in between ended it.
	const TArray<FStage> Lingering{{21, 0.0f}};
	TestFalse(TEXT("Its cast gesture sends nothing"), Bursts.Observe(Caster, Lingering, false, Now += 0.1, Stage));
	TestTrue(TEXT("A recast at the same stage bursts"),
		Bursts.Observe(Caster, TArray<FStage>{{21, 0.0f}, {22, 0.0f}}, true, Now += 0.1, Stage) && Stage == 0.0f);
	TestFalse(TEXT("but a late emitter of one windup, as its gesture begins, does not burst again"),
		Bursts.Observe(Caster, TArray<FStage>{{21, 0.0f}, {22, 0.0f}, {23, 0.0f}}, false, Now += 0.1, Stage));
	Now += FAcSpellWindupBursts::ForgetSeconds + 0.01;
	Bursts.Forget(Now);
	TestTrue(TEXT("A caster long unseen is forgotten, and bursts afresh"),
		Bursts.Observe(Caster, TArray<FStage>{{23, 0.0f}}, true, Now, Stage));

	// The burst pushes straight out from the orb on every side, once its front has spread there.
	const FVector Origin(50000.0, 0.0, 0.0);
	const FVector Orb(300.0, 200.0, 120.0);
	FAcSpellWakeFlights Flights;
	Flights.Burst(Origin + Orb, 10.0, FAcSpellWake{1.0f, 400.0f, 1.0f});
	AcWindWake::FState State;
	Flights.Build(10.3, Origin, 1.0f, State);
	TestEqual(TEXT("A burst is one wake"), State.Slots.Num(), 1);
	const FVector2D East = AcWindWake::Push(State, Orb + FVector(150.0, 0.0, -120.0), 0.0f);
	const FVector2D North = AcWindWake::Push(State, Orb + FVector(0.0, 150.0, -120.0), 0.0f);
	const FVector2D West = AcWindWake::Push(State, Orb + FVector(-150.0, 0.0, -120.0), 0.0f);
	TestTrue(TEXT("Grass east of the orb leans east"), East.X > 0.05 && FMath::Abs(East.Y) < 0.01);
	TestTrue(TEXT("north leans north"), North.Y > 0.05 && FMath::Abs(North.X) < 0.01);
	TestTrue(TEXT("west leans west"), West.X < -0.05);
	TestTrue(TEXT("Out of reach, nothing"), AcWindWake::Push(State, Orb + FVector(600.0, 0.0, -120.0), 0.0f).IsNearlyZero());
	Flights.Build(10.0 + FAcSpellWakeFlights::LifetimeSeconds + 0.01, Origin, 1.0f, State);
	TestEqual(TEXT("It rings down as a flight's wake does"), State.Slots.Num(), 0);
	return true;
}

#endif
