#include "AcCreatureDrool.h"
#include "AcCreatureBindings.h"
#include "AcCreaturePilotFx.h"
#include "AcCreaturePilotMaterial.h"
#include "AcCreaturePilotPayload.h"
#include "AcRuntimeSkeletalMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcCreatureDroolTest,
	"AcBridge.CreaturePilot.Drool", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcCreatureDroolTest::RunTest(const FString& Parameters)
{
	const TArray<FVector> Lip = {FVector(0.0,0.0,100.0),FVector(3.0,0.0,100.0),FVector(-3.0,0.0,100.0)};
	FAcCreatureDroolSim Sim;
	Sim.Reset(Lip,1.0,7);
	TestFalse(TEXT("each strand draws its own length, so no two hang alike"),
		Sim.Strands[0].MaxLength == Sim.Strands[1].MaxLength && Sim.Strands[1].MaxLength == Sim.Strands[2].MaxLength);
	// Hang still until a drop lets go.
	for (int32 Frame = 0; Frame < 600 && Sim.NumDrops() == 0; ++Frame) { Sim.Step(Lip,FVector::ZeroVector,1.0,1.0 / 60.0); }
	TestTrue(TEXT("a strand stretches until a drop lets go"),Sim.NumDrops() > 0);
	for (const FAcCreatureDroolSim::FStrand& Strand : Sim.Strands)
	{
		TestTrue(TEXT("a strand stays pinned to its point on the lip"),Strand.Points[0].Equals(Lip[&Strand - Sim.Strands.GetData()],0.001));
		TestTrue(TEXT("and hangs below it"),Strand.Points[FAcCreatureDroolSim::Segments].Z <= Strand.Points[0].Z + 0.001);
	}

	// The head lifts 40 cm: the hanging strands follow it, the falling drop does not (it fell with
	// the head before, in the stateless particle system).
	const double DropBefore = Sim.Drops[0].Position.Z;
	TArray<FVector> Raised = Lip;
	for (FVector& Point : Raised) { Point.Z += 40.0; }
	Sim.Step(Raised,FVector::ZeroVector,1.0,1.0 / 60.0);
	TestTrue(TEXT("a released drop keeps falling in world space when the head lifts"),Sim.Drops[0].Position.Z < DropBefore);
	TestTrue(TEXT("the strand's root rides the lip up"),Sim.Strands[0].Points[0].Equals(Raised[0],0.001));

	// A teleport (or an origin rebase) restarts the strands there rather than stretching them across.
	TArray<FVector> Far = Lip;
	for (FVector& Point : Far) { Point.X += 5000.0; }
	Sim.Step(Far,FVector::ZeroVector,1.0,1.0 / 60.0);
	TestTrue(TEXT("a teleport restarts each strand at its new anchor"),Sim.Strands[1].Points[FAcCreatureDroolSim::Segments].Equals(Far[1],0.001));
	TestEqual(TEXT("and drops it left behind in the old coordinates go"),Sim.NumDrops(),0);
	// The same holds on a zero-length frame.
	for (int32 Frame = 0; Frame < 600 && Sim.NumDrops() == 0; ++Frame) { Sim.Step(Far,FVector::ZeroVector,1.0,1.0 / 60.0); }
	Sim.Step(Lip,FVector::ZeroVector,1.0,0.0);
	TestTrue(TEXT("a jump on a zero-length frame still restarts and clears"),
		Sim.NumDrops() == 0 && Sim.Strands[0].Points[0].Equals(Lip[0],0.001));

	TArray<FAcCreatureDroolSim::FBlob> Blobs;
	Sim.GetBlobs(1.0,Blobs);
	TestTrue(TEXT("every drop draws"),Blobs.Num() >= Sim.NumDrops());

	// fx.json: bones must be the mesh's, unknown fields and out-of-range sway are refused.
	const TArray<FName> Bones = {TEXT("Bone_003"),TEXT("Bone_004")};
	FAcCreaturePilotFx Fx;
	FString Error;
	TestTrue(TEXT("a valid fx.json reads"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-1\",\"fur_sway_cm\":2.5,\"drool\":[{\"bone\":\"Bone_003\",\"position\":[0,-55.6,44]}]}"),
		Bones,Fx,Error) && Fx.FurSwayCm == 2.5f && Fx.Drool.Num() == 1 && Fx.Drool[0].Position.Equals(FVector(0.0,-55.6,44.0)));
	TestFalse(TEXT("a drool point on a bone the mesh lacks is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-1\",\"drool\":[{\"bone\":\"Part01\",\"position\":[0,0,0]}]}"),Bones,Fx,Error));
	TestFalse(TEXT("an unknown field is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-1\",\"glow\":1}"),Bones,Fx,Error));
	TestFalse(TEXT("a sway past 10 cm is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-1\",\"fur_sway_cm\":11}"),Bones,Fx,Error));
	// fx-2 adds the markings' glow; fx-1 may not carry it.
	TestTrue(TEXT("fx-2 reads a marking glow"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-2\",\"marking_glow\":1.5}"),Bones,Fx,Error) && Fx.MarkingGlow == 1.5f);
	TestTrue(TEXT("fx-1 still reads, unlit"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-1\"}"),Bones,Fx,Error) && Fx.MarkingGlow == 0.0f);
	TestFalse(TEXT("fx-1 carries no marking glow"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-1\",\"marking_glow\":1}"),Bones,Fx,Error));
	for (const TCHAR* Invalid : {TEXT("9"),TEXT("-1"),TEXT("true"),TEXT("\"1\"")})
	{
		TestFalse(FString::Printf(TEXT("a marking glow of %s is refused"),Invalid),AcReadCreaturePilotFx(
			FString::Printf(TEXT("{\"format\":\"mattekar-authored-creature-fx-2\",\"marking_glow\":%s}"),Invalid),Bones,Fx,Error));
	}
	// fx-3 adds the body's translucency (and keeps fx-2's glow); the earlier formats may not carry it.
	TestTrue(TEXT("fx-3 reads a translucency"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-3\",\"translucency\":0.4,\"marking_glow\":1}"),Bones,Fx,Error) &&
		Fx.Translucency == 0.4f && Fx.MarkingGlow == 1.0f);
	TestTrue(TEXT("fx-2 still reads, opaque"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-2\"}"),Bones,Fx,Error) && Fx.Translucency == 0.0f);
	TestFalse(TEXT("fx-2 carries no translucency"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-2\",\"translucency\":0.4}"),Bones,Fx,Error));
	for (const TCHAR* Invalid : {TEXT("1"),TEXT("-0.1"),TEXT("true")})
	{
		TestFalse(FString::Printf(TEXT("a translucency of %s is refused"),Invalid),AcReadCreaturePilotFx(
			FString::Printf(TEXT("{\"format\":\"mattekar-authored-creature-fx-3\",\"translucency\":%s}"),Invalid),Bones,Fx,Error));
	}
	// fx-5 adds the glow's breath; fx-4 may not carry it.
	TestTrue(TEXT("fx-5 reads a glow pulse"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-5\",\"glow_pulse\":{\"period_s\":5,\"depth\":0.45}}"),Bones,Fx,Error) &&
		Fx.GlowPulsePeriod == 5.0f && Fx.GlowPulseDepth == 0.45f);
	TestFalse(TEXT("fx-4 carries no glow pulse"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-4\",\"glow_pulse\":{\"period_s\":5,\"depth\":0.45}}"),Bones,Fx,Error));
	for (const TCHAR* Invalid : {TEXT("{\"period_s\":0.5,\"depth\":0.45}"),TEXT("{\"period_s\":5,\"depth\":1.5}"),
		TEXT("{\"period_s\":5}"),TEXT("5")})
	{
		TestFalse(FString::Printf(TEXT("a glow pulse of %s is refused"),Invalid),AcReadCreaturePilotFx(
			FString::Printf(TEXT("{\"format\":\"mattekar-authored-creature-fx-5\",\"glow_pulse\":%s}"),Invalid),Bones,Fx,Error));
	}
	// fx-6 adds biological/predator surface response; fx-5 may not carry it.
	TestTrue(TEXT("fx-6 reads surface response and acid drool"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-6\",\"surface_specular\":0.68,\"emissive_tint_cloth\":true,"
			"\"glow_wave_speed\":1.15,\"wet_coat\":{\"strength\":0.9,\"flow_speed\":0.65,\"darkening\":0.28},\"drool_style\":\"acid\"}"),
		Bones,Fx,Error) && FMath::IsNearlyEqual(Fx.SurfaceSpecular,0.68f) && Fx.bEmissiveTintCloth &&
		FMath::IsNearlyEqual(Fx.GlowWaveSpeed,1.15f) && FMath::IsNearlyEqual(Fx.WetStrength,0.9f) &&
		FMath::IsNearlyEqual(Fx.WetFlowSpeed,0.65f) && FMath::IsNearlyEqual(Fx.WetDarkening,0.28f) &&
		Fx.DroolStyle == EAcCreatureDroolStyle::Acid);
	TestTrue(TEXT("fx-6 reads blood drool and per-point drool style overrides"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-6\",\"drool_style\":\"saliva\",\"drool\":["
			"{\"bone\":\"Bone_003\",\"position\":[0,10,20],\"style\":\"blood\"},"
			"{\"bone\":\"Bone_004\",\"position\":[5,10,20]}]}"),
		Bones,Fx,Error) && Fx.DroolStyle == EAcCreatureDroolStyle::Saliva && Fx.Drool.Num() == 2 &&
		Fx.Drool[0].Style == EAcCreatureDroolStyle::Blood && Fx.Drool[1].Style == EAcCreatureDroolStyle::Saliva);
	TestTrue(TEXT("fx-7 reads magma_flow and magma bindings style"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"magma_flow\":1.45,\"bindings\":{"
			"\"style\":\"magma\",\"colour\":\"#FF4500\",\"strength\":0.95,\"width_cm\":12.0,\"strands\":4,"
			"\"dust_colour\":\"#3A3532\",\"dust_rate\":0.0,\"pebble_colour\":\"#0E0A09\",\"pebble_count\":0,"
			"\"links\":[{\"bone_a\":\"Bone_003\",\"position_a\":[0,0,100],\"bone_b\":\"Bone_004\",\"position_b\":[0,0,130]}],"
			"\"dust_points\":[]}}"),
		Bones,Fx,Error) && FMath::IsNearlyEqual(Fx.MagmaFlow,1.45f) && Fx.Bindings.IsSet() &&
		Fx.Bindings->Style == EAcCreatureBindingStyle::Magma);
	TestFalse(TEXT("out-of-range magma_flow is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"magma_flow\":3.0}"),Bones,Fx,Error));
	TestTrue(TEXT("fx-7 reads crystal_optical"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"translucency\":0.55,\"crystal_optical\":1.15}"),
		Bones,Fx,Error) && FMath::IsNearlyEqual(Fx.CrystalOptical,1.15f));
	TestTrue(TEXT("fx-7 reads crystal bindings style"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"translucency\":0.58,\"crystal_optical\":1.0,\"bindings\":{"
			"\"style\":\"crystal\",\"colour\":\"#D8F2FF\",\"strength\":1.0,\"width_cm\":4.0,\"strands\":2,"
			"\"dust_colour\":\"#E8F6FF\",\"dust_rate\":0.0,\"pebble_colour\":\"#FFFFFF\",\"pebble_count\":0,"
			"\"links\":[{\"bone_a\":\"Bone_003\",\"position_a\":[0,0,100],\"bone_b\":\"Bone_004\",\"position_b\":[0,0,130]}],"
			"\"dust_points\":[]}}"),
		Bones,Fx,Error) && Fx.Bindings.IsSet() && Fx.Bindings->Style == EAcCreatureBindingStyle::Crystal);
	TestFalse(TEXT("out-of-range crystal_optical is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"translucency\":0.55,\"crystal_optical\":2.5}"),
		Bones,Fx,Error));
	TestFalse(TEXT("unknown bindings style is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"bindings\":{"
			"\"style\":\"plasma\",\"colour\":\"#FF4500\",\"strength\":0.95,\"width_cm\":12.0,\"strands\":3,"
			"\"dust_colour\":\"#3A3532\",\"dust_rate\":0.0,\"pebble_colour\":\"#0E0A09\",\"pebble_count\":0,"
			"\"links\":[{\"bone_a\":\"Bone_003\",\"position_a\":[0,0,100],\"bone_b\":\"Bone_004\",\"position_b\":[0,0,130]}],"
			"\"dust_points\":[]}}"),
		Bones,Fx,Error));
	TestFalse(TEXT("fx-5 carries no per-point drool style"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-5\",\"drool\":[{\"bone\":\"Bone_003\",\"position\":[0,0,0],\"style\":\"blood\"}]}"),
		Bones,Fx,Error));
	TestFalse(TEXT("invalid per-point drool style is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-6\",\"drool\":[{\"bone\":\"Bone_003\",\"position\":[0,0,0],\"style\":\"lava\"}]}"),
		Bones,Fx,Error));
	TestFalse(TEXT("fx-5 carries no surface_specular"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-5\",\"surface_specular\":0.5}"),Bones,Fx,Error));
	TestFalse(TEXT("invalid drool_style is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-6\",\"drool_style\":\"lava\"}"),Bones,Fx,Error));
	TestFalse(TEXT("out-of-range wet_coat darkening is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-6\",\"wet_coat\":{\"strength\":0.9,\"flow_speed\":0.6,\"darkening\":0.9}}"),
		Bones,Fx,Error));
	// Mixed per-anchor drool styles propagate onto both strands and released drops.
	FAcCreatureDroolSim MixedSim;
	const TArray<int32> MixedStyles = {0, 2, 1};
	MixedSim.Reset(Lip,1.0,11,MixedStyles);
	for (int32 Frame = 0; Frame < 600 && MixedSim.NumDrops() == 0; ++Frame) { MixedSim.Step(Lip,FVector::ZeroVector,1.0,1.0 / 60.0); }
	TestTrue(TEXT("mixed drool strands keep their assigned styles"),
		MixedSim.Strands[0].Style == 0 && MixedSim.Strands[1].Style == 2 && MixedSim.Strands[2].Style == 1);
	TestTrue(TEXT("mixed drool releases drops carrying their strand style"),
		MixedSim.NumDrops() > 0 && MixedStyles.Contains(MixedSim.Drops[0].Style));
	// fx-4 adds flares on the mesh's bones, their colour sRGB; the earlier formats may not carry them.
	auto FlareJson = [](const TCHAR* Format, const TCHAR* Flare)
	{
		return FString::Printf(TEXT("{\"format\":\"mattekar-authored-creature-fx-%s\",\"translucency\":0.4,\"flares\":[%s]}"),
			Format,Flare);
	};
	const TCHAR* const Crystal =
		TEXT("{\"bone\":\"Bone_004\",\"position\":[1,22,163.5],\"colour\":\"#FF0000\",\"size_cm\":30,\"strength\":2}");
	TestTrue(TEXT("fx-4 reads a flare"),AcReadCreaturePilotFx(FlareJson(TEXT("4"),Crystal),Bones,Fx,Error) &&
		Fx.Flares.Num() == 1 && Fx.Flares[0].Bone == FName(TEXT("Bone_004")) && Fx.Flares[0].Position.Equals(FVector(1.0,22.0,163.5)) &&
		Fx.Flares[0].Colour.Equals(FLinearColor(1.0f,0.0f,0.0f)) && Fx.Flares[0].SizeCm == 30.0f && Fx.Flares[0].Strength == 2.0f &&
		Fx.Translucency == 0.4f);
	TestFalse(TEXT("fx-3 carries no flares"),AcReadCreaturePilotFx(FlareJson(TEXT("3"),Crystal),Bones,Fx,Error));
	for (const TCHAR* Invalid : {
		TEXT("{\"bone\":\"Bone_009\",\"position\":[0,0,0],\"colour\":\"#FF0000\",\"size_cm\":30,\"strength\":2}"),
		TEXT("{\"bone\":\"Bone_004\",\"position\":[0,0,0],\"colour\":\"red\",\"size_cm\":30,\"strength\":2}"),
		TEXT("{\"bone\":\"Bone_004\",\"position\":[0,0,0],\"colour\":\"#FF00GG\",\"size_cm\":30,\"strength\":2}"),
		TEXT("{\"bone\":\"Bone_004\",\"position\":[0,0,0],\"colour\":\"#FF0000\",\"size_cm\":1,\"strength\":2}"),
		TEXT("{\"bone\":\"Bone_004\",\"position\":[0,0,0],\"colour\":\"#FF0000\",\"size_cm\":30,\"strength\":9}"),
		TEXT("{\"bone\":\"Bone_004\",\"position\":[0,0,0],\"colour\":\"#FF0000\",\"size_cm\":30}")})
	{
		TestFalse(FString::Printf(TEXT("the flare %s is refused"),Invalid),AcReadCreaturePilotFx(FlareJson(TEXT("4"),Invalid),Bones,Fx,Error));
	}

	// fx-7 adds floating-construct bindings (filaments, orbiting pebbles, velocity-reactive dust); fx-6 may not carry them.
	const TCHAR* const ValidBindingsJson =
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"bindings\":{"
			"\"colour\":\"#E69E4A\",\"strength\":1.4,\"width_cm\":3.2,\"strands\":3,"
			"\"dust_colour\":\"#8C8378\",\"dust_rate\":1.0,\"pebble_colour\":\"#524E49\",\"pebble_count\":2,"
			"\"links\":[{\"bone_a\":\"Bone_003\",\"position_a\":[0,0,100],\"bone_b\":\"Bone_004\",\"position_b\":[0,0,125]}],"
			"\"dust_points\":[{\"bone\":\"Bone_004\",\"position\":[0,0,124],\"radius_cm\":16}]}}");
	TestTrue(TEXT("fx-7 reads bindings"),AcReadCreaturePilotFx(ValidBindingsJson,Bones,Fx,Error) &&
		Fx.Bindings.IsSet() && Fx.Bindings->Strands == 3 && Fx.Bindings->PebbleCount == 2 &&
		Fx.Bindings->Links.Num() == 1 && FMath::IsNearlyEqual(Fx.Bindings->Links[0].RestLengthCm,25.0) &&
		Fx.Bindings->DustPoints.Num() == 1 && FMath::IsNearlyEqual(Fx.Bindings->DustPoints[0].RadiusCm,16.0f));
	TestFalse(TEXT("fx-6 carries no bindings"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-6\",\"bindings\":{"
			"\"colour\":\"#E69E4A\",\"strength\":1.4,\"width_cm\":3.2,\"strands\":3,"
			"\"dust_colour\":\"#8C8378\",\"dust_rate\":1.0,\"pebble_colour\":\"#524E49\",\"pebble_count\":2,"
			"\"links\":[{\"bone_a\":\"Bone_003\",\"position_a\":[0,0,100],\"bone_b\":\"Bone_004\",\"position_b\":[0,0,125]}],"
			"\"dust_points\":[]}}"),
		Bones,Fx,Error));
	TestFalse(TEXT("bindings link naming an unknown bone is refused"),AcReadCreaturePilotFx(
		TEXT("{\"format\":\"mattekar-authored-creature-fx-7\",\"bindings\":{"
			"\"colour\":\"#E69E4A\",\"strength\":1.4,\"width_cm\":3.2,\"strands\":3,"
			"\"dust_colour\":\"#8C8378\",\"dust_rate\":1.0,\"pebble_colour\":\"#524E49\",\"pebble_count\":2,"
			"\"links\":[{\"bone_a\":\"Bone_003\",\"position_a\":[0,0,100],\"bone_b\":\"MissingBone\",\"position_b\":[0,0,125]}],"
			"\"dust_points\":[]}}"),
		Bones,Fx,Error));

	// FAcCreatureBindingsSim: intact links swirl curved ribbons, motes and physical shards; collapse snuffs them out; dust is velocity-gated.
	FAcCreatureBindingsSim BindSim;
	TArray<FAcCreatureBindingsSim::FLinkPose> Links = {{FVector(0,0,100), FVector(0,0,125), 25.0}};
	TArray<FAcCreatureBindingsSim::FDustSource> DustSrc = {{FVector(0,0,124), 16.0}};
	BindSim.Reset(Links,DustSrc,8,3,1.0,42,true);
	BindSim.Step(Links,DustSrc,FVector::ZeroVector,1.0f,8,3,1.0,1.0 / 60.0,true);
	TArray<FAcCreatureBindingsSim::FVortexRibbonInstance> Ribbons;
	TArray<FAcCreatureBindingsSim::FVortexMoteInstance> Motes;
	TArray<FAcCreatureBindingsSim::FPebbleInstance> Chips;
	BindSim.GetVortexRibbons(6.5f,1.0,Ribbons);
	BindSim.GetVortexMotes(1.0,Motes);
	BindSim.GetPebbles(1.0,Chips);
	TestTrue(TEXT("intact link emits curved swirling magic ribbons"),Ribbons.Num() > 0);
	TestTrue(TEXT("intact link emits twinkling arcane motes"),Motes.Num() > 0);
	TestEqual(TEXT("intact link holds 8 physical swirling granite shards"),Chips.Num(),8);
	TestEqual(TEXT("stationary idle starts without excess dust"),BindSim.NumDustPuffs(),0);
	// Move the boulder rapidly across 0.5 s and confirm velocity-gated dust spawns and falls.
	for (int32 Frame = 0; Frame < 30; ++Frame)
	{
		DustSrc[0].Position.X += 4.0;
		BindSim.Step(Links,DustSrc,FVector::ZeroVector,1.0f,8,3,1.0,1.0 / 60.0,true);
	}
	TestTrue(TEXT("moving limb sheds falling dust puffs"),BindSim.NumDustPuffs() > 0);
	// Extending punch (100 cm) stays actively bound; rubble collapse (220 cm) snuffs the vortex off immediately.
	Links[0].PointB = FVector(0,0,200);
	BindSim.Step(Links,DustSrc,FVector::ZeroVector,1.0f,8,3,1.0,1.0 / 60.0,true);
	BindSim.GetVortexRibbons(6.5f,1.0,Ribbons);
	TestTrue(TEXT("extending punch stays actively bound"),Ribbons.Num() > 0);
	Links[0].PointB = FVector(0,0,320);
	BindSim.Step(Links,DustSrc,FVector::ZeroVector,1.0f,8,3,1.0,1.0 / 60.0,true);
	BindSim.GetVortexRibbons(6.5f,1.0,Ribbons);
	TestEqual(TEXT("collapsed rubble gap snuffs ribbons off"),Ribbons.Num(),0);
	// Corpse state starts with zero live ribbons, motes or hovering shards.
	Links[0].PointB = FVector(0,0,125);
	BindSim.Reset(Links,DustSrc,8,3,1.0,42,false);
	BindSim.GetVortexRibbons(6.5f,1.0,Ribbons);
	BindSim.GetVortexMotes(1.0,Motes);
	BindSim.GetPebbles(1.0,Chips);
	TestEqual(TEXT("corpse starts with no vortex ribbons"),Ribbons.Num(),0);
	TestEqual(TEXT("corpse starts with no vortex motes"),Motes.Num(),0);
	TestEqual(TEXT("corpse starts with no hovering shards"),Chips.Num(),0);

	// Magma-style bindings keep fixed strand count across continuous sagging cycles and shed globs that splatter/cool on the ground.
	FAcCreatureBindingsSim MagmaBindSim;
	MagmaBindSim.Reset(Links,DustSrc,0,4,1.0,77,true);
	TArray<FAcCreatureBindingsSim::FMagmaStrand> MagmaStrands;
	TArray<FAcCreatureBindingsSim::FMagmaGlobInstance> MagmaGlobs;
	bool bAlwaysFourStrands = true;
	bool bSawGroundedSpatter = false;
	for (int32 Frame = 0; Frame < 300; ++Frame)
	{
		DustSrc[0].Position.X = 18.0 * FMath::Sin(Frame * 0.14);
		Links[0].PointB = FVector(15.0 * FMath::Sin(Frame * 0.12),0.0,125.0 + 10.0 * FMath::Cos(Frame * 0.12));
		MagmaBindSim.Step(Links,DustSrc,FVector::ZeroVector,0.0f,0,4,1.0,1.0 / 60.0,true,true,0.0);
		MagmaBindSim.GetMagmaStrands(12.0f,1.0,MagmaStrands);
		bAlwaysFourStrands &= (MagmaStrands.Num() == 4);
		MagmaBindSim.GetMagmaGlobs(MagmaGlobs);
		for (const FAcCreatureBindingsSim::FMagmaGlobInstance& Glob : MagmaGlobs)
		{
			if (Glob.Grounded > 0.5f && Glob.ScaleCm.X > Glob.ScaleCm.Z * 2.0)
			{
				bSawGroundedSpatter = true;
			}
		}
	}
	TestTrue(TEXT("magma bindings keep a fixed 4-strand topology across sag/shed cycles"),bAlwaysFourStrands);
	TestTrue(TEXT("magma bindings shed globs that flatten into cooling ground splatter puddles"),bSawGroundedSpatter);

	// mesh.json: a 21st value per vertex row is the fur sway weight, carried in the vertex colour.
	auto MeshJson = [](const TCHAR* Extra, const TCHAR* LastExtra)
	{
		const FString Row = TEXT("[0,0,0, 0,0,1, 1,0,0, 1, 0,0, 0,0,0,0, 1,0,0,0");
		return FString::Printf(TEXT("{\"format\":\"mattekar-authored-creature-pilot-1\",\"bones\":[[\"Root\",-1,0,0,0,0,0,0,1]],")
			TEXT("\"vertices\":[%s%s],%s%s],%s%s]],\"indices\":[0,1,2]}"),*Row,Extra,*Row,Extra,*Row,LastExtra);
	};
	FAcRuntimeSkeletalMeshData Mesh;
	TestTrue(TEXT("rows without the sway weight read, with no vertex colours"),
		AcReadCreaturePilotPayload(MeshJson(TEXT(""),TEXT("")),Mesh,Error) && !Mesh.bVertexColors);
	TestTrue(TEXT("a sway weight on every row rides the vertex colour's red channel"),
		AcReadCreaturePilotPayload(MeshJson(TEXT(",0.5"),TEXT(",1")),Mesh,Error) && Mesh.bVertexColors &&
		Mesh.Vertices[0].Color.R == 128 && Mesh.Vertices[2].Color.R == 255);
	TestFalse(TEXT("rows of mixed width are refused"),AcReadCreaturePilotPayload(MeshJson(TEXT(",0.5"),TEXT("")),Mesh,Error));
	TestFalse(TEXT("a sway weight outside 0-1 is refused"),AcReadCreaturePilotPayload(MeshJson(TEXT(",0.5"),TEXT(",1.5")),Mesh,Error));

	// Per-instance corpse material cloning unwraps a shared MID to its non-dynamic parent and preserves overrides.
	UMaterial* DefaultMat = UMaterial::GetDefaultMaterial(MD_Surface);
	UMaterialInstanceDynamic* SharedMid = UMaterialInstanceDynamic::Create(DefaultMat, GetTransientPackage());
	if (TestNotNull(TEXT("shared MID created for clone test"), SharedMid))
	{
		SharedMid->SetScalarParameterValue(TEXT("EmissiveStrength"), 1.0f);
		SharedMid->SetScalarParameterValue(TEXT("SurfaceSpecular"), 0.68f);
		UMaterialInstanceDynamic* CorpseMid = AcCloneCreaturePilotMaterialInstance(SharedMid, GetTransientPackage());
		if (TestNotNull(TEXT("corpse MID clones from shared MID without warning"), CorpseMid))
		{
			TestTrue(TEXT("corpse MID parents to non-dynamic master"), CorpseMid->Parent == DefaultMat);
			float Specular = 0.0f;
			TestTrue(TEXT("corpse MID preserves scalar overrides"),
				CorpseMid->GetScalarParameterValue(TEXT("SurfaceSpecular"), Specular) &&
				FMath::IsNearlyEqual(Specular, 0.68f, 1e-4f));
			CorpseMid->SetScalarParameterValue(TEXT("EmissiveStrength"), 0.0f);
			float SharedGlow = 0.0f;
			float CorpseGlow = 1.0f;
			SharedMid->GetScalarParameterValue(TEXT("EmissiveStrength"), SharedGlow);
			CorpseMid->GetScalarParameterValue(TEXT("EmissiveStrength"), CorpseGlow);
			TestTrue(TEXT("extinguishing corpse MID leaves shared living MID lit"),
				FMath::IsNearlyEqual(SharedGlow, 1.0f, 1e-4f) && FMath::IsNearlyEqual(CorpseGlow, 0.0f, 1e-4f));
		}
	}
	return true;
}
#endif
