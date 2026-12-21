#if WITH_DEV_AUTOMATION_TESTS

#include "AcLightningBoltMesh.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLightningBoltEnvelopeTest,
	"Mattekar.Weather.LightningBoltEnvelope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLightningBoltEnvelopeTest::RunTest(const FString&)
{
	const float FullDur = AcLightningBolt::StrikeDurationSeconds(42u, false, EAcLightningStrikeKind::CloudToGround);
	const float ReducedDur = AcLightningBolt::StrikeDurationSeconds(42u, true, EAcLightningStrikeKind::CloudToGround);
	TestTrue(TEXT("Full strike lasts at least 0.4 s for multi-restrike visibility"), FullDur >= 0.40f && FullDur <= 0.65f);
	TestTrue(TEXT("Reduced strike uses a brief smooth bell"), ReducedDur >= 0.25f && ReducedDur <= 0.45f);

	// Out-of-range elapsed time produces zero radiance.
	const FAcLightningEnvelopeSample Before = AcLightningBolt::EvaluateEnvelope(-0.01f, FullDur, 42u, false, EAcLightningStrikeKind::CloudToGround);
	const FAcLightningEnvelopeSample After = AcLightningBolt::EvaluateEnvelope(FullDur + 0.01f, FullDur, 42u, false, EAcLightningStrikeKind::CloudToGround);
	TestEqual(TEXT("Before start is silent"), Before.CoreIntensity, 0.0f);
	TestEqual(TEXT("After end is silent"), After.CoreIntensity, 0.0f);

	// Stepped leader starts partially revealed before the main return stroke peaks.
	const FAcLightningEnvelopeSample Early = AcLightningBolt::EvaluateEnvelope(FullDur * 0.03f, FullDur, 42u, false, EAcLightningStrikeKind::CloudToGround);
	const FAcLightningEnvelopeSample Peak = AcLightningBolt::EvaluateEnvelope(FullDur * 0.12f, FullDur, 42u, false, EAcLightningStrikeKind::CloudToGround);
	const FAcLightningEnvelopeSample Tail = AcLightningBolt::EvaluateEnvelope(FullDur * 0.85f, FullDur, 42u, false, EAcLightningStrikeKind::CloudToGround);
	TestTrue(TEXT("Stepped leader progresses downward"), Early.BoltProgress > 0.0f && Early.BoltProgress < 1.0f);
	TestTrue(TEXT("Return stroke reaches full progression and high radiance"),
		Peak.BoltProgress >= 0.99f && Peak.CoreIntensity > 0.85f && Peak.ImpactIntensity > 0.8f);
	TestTrue(TEXT("Afterglow shifts late tail toward ionized blue-violet"),
		Tail.Afterglow > Peak.Afterglow && Tail.CoreIntensity < Peak.CoreIntensity);

	// Intracloud strikes emit no ground touchdown flare and stronger cloud scatter than ground flash.
	const FAcLightningEnvelopeSample SheetPeak = AcLightningBolt::EvaluateEnvelope(
		FullDur * 0.18f, FullDur, 99u, false, EAcLightningStrikeKind::Intracloud);
	TestEqual(TEXT("Intracloud has zero touchdown impact flare"), SheetPeak.ImpactIntensity, 0.0f);
	TestTrue(TEXT("Intracloud drives strong cloud core glow"), SheetPeak.CloudCoreIntensity > 0.9f);
	TestTrue(TEXT("Intracloud ground flash stays softer than cloud-to-ground"), SheetPeak.GroundFlashIntensity <= 0.55f);

	// Reduced-flashes mode must be strictly unimodal (single smooth rise then fall, zero strobe).
	int32 DirectionChanges = 0;
	int32 LastDir = 0;
	float PrevVal = 0.0f;
	float MaxGround = 0.0f;
	for (int32 Step = 1; Step <= 64; ++Step)
	{
		const float T = ReducedDur * (static_cast<float>(Step) / 65.0f);
		const FAcLightningEnvelopeSample S = AcLightningBolt::EvaluateEnvelope(
			T, ReducedDur, 42u, true, EAcLightningStrikeKind::CloudToGround);
		MaxGround = FMath::Max(MaxGround, S.GroundFlashIntensity);
		const float Delta = S.CoreIntensity - PrevVal;
		const int32 Dir = Delta > 1e-4f ? 1 : (Delta < -1e-4f ? -1 : 0);
		if (Dir != 0 && LastDir != 0 && Dir != LastDir)
		{
			++DirectionChanges;
		}
		if (Dir != 0)
		{
			LastDir = Dir;
		}
		PrevVal = S.CoreIntensity;
	}
	TestEqual(TEXT("Reduced-flashes curve is unimodal (no strobing restrikes)"), DirectionChanges, 1);
	TestTrue(TEXT("Reduced-flashes ground flash stays capped"), MaxGround > 0.15f && MaxGround <= 0.40f);

	// Perceptual thunder arrival delay: close CG strikes crack almost immediately while far bolts roll in later.
	const float CloseCgDelay = AcLightningBolt::ThunderArrivalDelaySeconds(300.0f, false);
	const float MidCgDelay = AcLightningBolt::ThunderArrivalDelaySeconds(800.0f, false);
	const float FarCgDelay = AcLightningBolt::ThunderArrivalDelaySeconds(1400.0f, false);
	const float CloseSheetDelay = AcLightningBolt::ThunderArrivalDelaySeconds(300.0f, true);
	const float FarSheetDelay = AcLightningBolt::ThunderArrivalDelaySeconds(1400.0f, true);
	TestTrue(TEXT("Closest CG bolt cracks immediately during the flash"), CloseCgDelay >= 0.08f && CloseCgDelay <= 0.16f);
	TestTrue(TEXT("CG arrival delay increases monotonically with distance"),
		CloseCgDelay < MidCgDelay && MidCgDelay < FarCgDelay && FarCgDelay >= 1.8f && FarCgDelay <= 2.3f);
	TestTrue(TEXT("Intracloud sheet thunder follows smoothly behind the flash"),
		CloseSheetDelay > CloseCgDelay && CloseSheetDelay < FarSheetDelay);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcLightningBoltGeometryTest,
	"Mattekar.Weather.LightningBoltGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcLightningBoltGeometryTest::RunTest(const FString&)
{
	auto ValidateGeometry = [this](const TCHAR* Label, const FAcLightningBoltGeometry& Geom, bool bExpectImpact)
	{
		TestTrue(FString::Printf(TEXT("%s has vertices"), Label), Geom.Vertices.Num() >= 64);
		TestEqual(FString::Printf(TEXT("%s UV count matches vertices"), Label), Geom.UVs.Num(), Geom.Vertices.Num());
		TestEqual(FString::Printf(TEXT("%s color count matches vertices"), Label), Geom.Colors.Num(), Geom.Vertices.Num());
		TestTrue(FString::Printf(TEXT("%s triangles are multiples of 3"), Label),
			Geom.Triangles.Num() >= 60 && (Geom.Triangles.Num() % 3) == 0);
		for (const int32 Index : Geom.Triangles)
		{
			if (Index < 0 || Index >= Geom.Vertices.Num())
			{
				AddError(FString::Printf(TEXT("%s has out-of-range triangle index %d"), Label, Index));
				return false;
			}
		}
		bool bHasImpact = false;
		bool bHasBranches = false;
		for (int32 V = 0; V < Geom.Vertices.Num(); ++V)
		{
			if (!Geom.Vertices[V].ContainsNaN())
			{
				if (Geom.Colors[V].B > 0.5f) { bHasImpact = true; }
				if (Geom.Colors[V].B < 0.5f && Geom.Colors[V].G < 0.5f) { bHasBranches = true; }
			}
			else
			{
				AddError(FString::Printf(TEXT("%s has NaN vertex"), Label));
				return false;
			}
		}
		TestEqual(FString::Printf(TEXT("%s touchdown impact quad presence"), Label), bHasImpact, bExpectImpact);
		TestTrue(FString::Printf(TEXT("%s generates branching arms"), Label), bHasBranches);
		return true;
	};

	FAcLightningBoltGeometry CgGeom;
	AcLightningBolt::BuildBoltGeometry(
		FVector(0.0, 0.0, 0.0),
		FVector(15000.0, -10000.0, -240000.0),
		FVector(-210000.0, 0.0, -235000.0),
		EAcLightningStrikeKind::CloudToGround, 1337u, CgGeom);
	if (!ValidateGeometry(TEXT("CloudToGround"), CgGeom, true))
	{
		return false;
	}

	FAcLightningBoltGeometry SheetGeom;
	AcLightningBolt::BuildBoltGeometry(
		FVector(0.0, 0.0, 0.0),
		FVector(25000.0, 210000.0, 12000.0),
		FVector(-260000.0, 105000.0, -240000.0),
		EAcLightningStrikeKind::Intracloud, 7331u, SheetGeom);
	if (!ValidateGeometry(TEXT("Intracloud"), SheetGeom, false))
	{
		return false;
	}

	// Deterministic across repeated builds with the same seed.
	FAcLightningBoltGeometry CgRepeat;
	AcLightningBolt::BuildBoltGeometry(
		FVector(0.0, 0.0, 0.0),
		FVector(15000.0, -10000.0, -240000.0),
		FVector(-210000.0, 0.0, -235000.0),
		EAcLightningStrikeKind::CloudToGround, 1337u, CgRepeat);
	TestEqual(TEXT("Same seed produces identical vertex count"), CgRepeat.Vertices.Num(), CgGeom.Vertices.Num());
	TestEqual(TEXT("Same seed produces identical first vertex"), CgRepeat.Vertices[0], CgGeom.Vertices[0]);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
