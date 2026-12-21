#include "AcEarthPillars.h"

#include "AcDungeonGeneration.h"
#include "AcExcavatedPassageMesh.h"
#include "AcHoltburgPresentationComponent.h"
#include "AcWorldStreamerTypes.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "KismetProceduralMeshLibrary.h"
#include "Misc/AutomationTest.h"
#endif

TOptional<AcEarthPillars::FSupport> AcEarthPillars::Fit(const FAcEnvCell& Cell, const FAcScenePlacement& Placement)
{
	// Full-height supports in flat passage kits. Exclude hanging stones,
	// ramps and partial-height placements, even when the Setup is shared.
	switch (Cell.ShapeKey >> 16)
	{
	case 0x125: case 0x126: case 0x129: case 0x181: case 0x183: break;
	default: return {};
	}
	// Setup physics cylinders in centimetres. The two narrower rocks
	// have eccentric pivots, so rotate their offsets before changing frame.
	FVector Offset = FVector::ZeroVector;
	double Radius = 0.;
	switch (Placement.ModelId)
	{
	case 0x02000205: Offset.X = 22.; Radius = 53.7; break;
	case 0x02000208: Offset = FVector(-9., -2., 0.); Radius = 39.7; break;
	case 0x02000209: Radius = 50.; break;
	default: return {};
	}
	const FVector Local = Cell.AcRot.UnrotateVector((Placement.AcPos - Cell.AcPos) * 100. + Placement.AcRot.RotateVector(Offset));
	if (!FMath::IsNearlyEqual(Local.Z, 187.5, 3.) || Placement.AcRot.GetUpVector().Z < .999 ||
		!FMath::IsNearlyEqual(Placement.Scale, 1.f))
	{
		return {};
	}
	return FSupport{FVector2D(FMath::RoundToDouble(Local.X), -FMath::RoundToDouble(Local.Y)), Radius};
}

TArray<AcEarthPillars::FSupport> AcEarthPillars::Collect(const FAcEnvCell& Cell, AcDungeonGeneration::FKeyWriter& Writer)
{
	TArray<FSupport> Supports;
	for (const FAcScenePlacement& Placement : Cell.Statics)
	{
		if (const TOptional<FSupport> Support = Fit(Cell, Placement))
		{
			Supports.Add(*Support);
		}
	}
	Writer.Word(Supports.Num());
	for (const FSupport& Support : Supports)
	{
		Writer.Vector(FVector(Support.Center, Support.Radius));
	}
	return Supports;
}

// Keep the walking band close to the cylinder. Let the same tilted beds
// break into buttresses below the ankle and a spreading fan above head height.
static FVector PillarPoint(const AcEarthPillars::FSupport& Support, double Phase, double Angle, double Height)
{
	const double Turn = Angle + Phase + Height * (.0048 + .002 * FMath::Sin(Phase)) + .13 * FMath::Sin(Height * .029 + Phase);
	const double Rib = FMath::Cos(3. * Turn + .68 * FMath::Sin(2. * Angle + Phase));
	const double Spur = FMath::Sin(5. * Turn - Phase - Height * .009);
	const double Bed = Height + 18. * FMath::Cos(Angle + Phase) + 6. * Rib;
	const double Split = FMath::Max(0., 1. - 3.3 * FMath::Abs(FMath::Sin(.043 * Bed + Phase)));
	const double Foot = FMath::Square(FMath::Max(0., 1. - Height / 62.));
	const double Shoulder = FMath::Pow(FMath::Max(0., (Height + 24. * Rib - 214.) / 171.), 1.32);
	const double Cleft = FMath::Square(FMath::Max(0., -Rib)) * (1. - .4 * Spur);
	const double Relief = 4.8 * Rib + 2.7 * Spur - 4.8 * Cleft - 3.4 * Split + 3.2 * FMath::Cos((Bed - 42.) * .028);
	const double Radius = Support.Radius + FMath::Clamp(Relief, -8., 6.) +
		Foot * (20. + 12. * Rib + 6. * Spur) + Shoulder * (62. + 10. * Rib + 6. * Spur - 12. * Split);
	const FVector2D Lean = FVector2D(FMath::Cos(Phase), FMath::Sin(Phase)) * (2. * FMath::Sin(Bed * .023) + 14. * Shoulder);
	return FVector(Support.Center + Lean + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius, Height);
}

TArray<FProcMeshSection> AcEarthPillars::Build(TConstArrayView<FSupport> Supports)
{
	TArray<FProcMeshSection> Levels;
	for (const int32 Sides : {32, 20, 12})
	{
		FProcMeshSection& Section = Levels.AddDefaulted_GetRef();
		const int32 Rows = Sides + 4;
		for (const FSupport& Support : Supports)
		{
			const double Phase = Support.Center.X * .037 + Support.Center.Y * .057 + Support.Radius;
			for (int32 Row = 0; Row <= Rows; ++Row)
			{
				const uint32 Start = Section.ProcVertexBuffer.Num();
				for (int32 Side = 0; Side < Sides; ++Side)
				{
					const double Angle = 2. * UE_DOUBLE_PI * Side / Sides;
					const double Height = -8. + 458. * Row / Rows;
					FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
					Vertex.Position = PillarPoint(Support, Phase, Angle, Height);
					const FVector Across = PillarPoint(Support, Phase, Angle + .04, Height) - PillarPoint(Support, Phase, Angle - .04, Height);
					const FVector Up = PillarPoint(Support, Phase, Angle, Height + 3.) - PillarPoint(Support, Phase, Angle, Height - 3.);
					Vertex.Normal = FVector::CrossProduct(Across, Up).GetSafeNormal();
					Vertex.Tangent = FProcMeshTangent(Across.GetSafeNormal(), false);
					Vertex.UV0 = FVector2D(Vertex.Position.Y, -Vertex.Position.X) / 100.;
					const double Dust = 1. - FMath::SmoothStep(0., 18., Height);
					Vertex.Color = FColor(0, FMath::RoundToInt(210. * Dust), 128, FMath::RoundToInt(255. * FMath::SmoothStep(176., 249., Height)));
					Section.SectionLocalBox += Vertex.Position;
					if (Row > 0)
					{
						const uint32 A = Start + Side;
						const uint32 B = Start + (Side + 1) % Sides;
						Section.ProcIndexBuffer.Append({A - Sides, A, B, A - Sides, B, B - Sides});
					}
				}
			}
			// Small fans of fallen chips break the contact line. Keep the
			// same large stones when the finer grit drops out with distance.
			FRandomStream Random(FMath::RoundToInt(Phase * 1000.));
			for (int32 Fan = 0; Fan < 3; ++Fan)
			{
				const double Bearing = Phase + 2.1 * Fan + Random.FRandRange(-.6f, .6f);
				for (int32 Chip = 0; Chip < 6; ++Chip)
				{
					const double Turn = Bearing + Random.FRandRange(-.42f, .42f);
					const double Radius = Random.FRandRange(2.f, 9.f);
					const FVector Foot = PillarPoint(Support, Phase, Turn, 0.);
					const FVector Seat = Foot + (Foot - FVector(Support.Center, 0.)).GetSafeNormal() * Random.FRandRange(-2.f, 13.f);
					const uint32 Seed = Random.GetUnsignedInt();
					if (Radius >= 6. - Sides / 8. && Seat.GetAbsMax() + Radius < 499.)
					{
						AcExcavatedPassageMesh::AddStone(Section, Seat, Radius, Seed, false);
					}
				}
			}
		}
	}
	return Levels;
}

static const FName PillarsInstalled(TEXT("MattekarEarthPillarsInstalled"));

void UAcEarthPillarBinding::Bind(const UMeshComponent& Shell, UMeshComponent& Prop)
{
	if (Shell.ComponentHasTag(PillarsInstalled))
	{
		UAcHoltburgPresentationComponent::ReplaceSource(Prop, nullptr, EAcPresentationLighting::SourceProxy);
		return;
	}
	AActor* Owner = Shell.GetOwner();
	UAcEarthPillarBinding* Binding = Owner->FindComponentByClass<UAcEarthPillarBinding>();
	if (!Binding)
	{
		Binding = NewObject<UAcEarthPillarBinding>(Owner);
		Owner->AddInstanceComponent(Binding);
		Binding->RegisterComponent();
	}
	Binding->Pending.Add(&Prop);
}

void UAcEarthPillarBinding::Installed(UMeshComponent& Shell)
{
	Shell.ComponentTags.AddUnique(PillarsInstalled);
	if (UAcEarthPillarBinding* Binding = Shell.GetOwner()->FindComponentByClass<UAcEarthPillarBinding>())
	{
		for (const TWeakObjectPtr<UMeshComponent>& Weak : Binding->Pending)
		{
			if (UMeshComponent* Prop = Weak.Get())
			{
				Bind(Shell, *Prop);
			}
		}
		Binding->Pending.Reset();
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcEarthPillarTest, "Mattekar.WorldStream.EarthTunnel.Pillar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcEarthPillarTest::RunTest(const FString&)
{
	FAcEnvCell Cell;
	Cell.ShapeKey = 0x01260000;
	Cell.AcPos = FVector(40., -30., -18.);
	Cell.AcRot = FRotator(0., 90., 0.).Quaternion();
	FAcScenePlacement Placement;
	Placement.ModelId = 0x02000205;
	Placement.AcPos = Cell.AcPos + FVector(2., 1., 1.875);
	Placement.AcRot = FRotator(0., 180., 0.).Quaternion();
	const TOptional<AcEarthPillars::FSupport> Support = AcEarthPillars::Fit(Cell, Placement);
	if (!TestTrue(TEXT("Fits an upright pillar"), Support.IsSet())) { return false; }
	TestTrue(TEXT("The offset rotates with the setup before changing handedness"), Support->Center.Equals(FVector2D(100., 178.)));
	for (const FProcMeshSection& Section : AcEarthPillars::Build(MakeArrayView(&Support.GetValue(), 1)))
	{
		TestTrue(TEXT("Foot and crown embed in the room"), Section.SectionLocalBox.Min.Z < 0. && Section.SectionLocalBox.Max.Z > 420.);
		// Derive normals from the actual triangle order using Unreal's winding convention.
		TArray<FVector> Positions, DerivedNormals;
		TArray<int32> Triangles;
		TArray<FProcMeshTangent> Tangents;
		for (const FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
		{
			Positions.Add(Vertex.Position);
		}
		for (const uint32 Index : Section.ProcIndexBuffer)
		{
			Triangles.Add(static_cast<int32>(Index));
		}
		UKismetProceduralMeshLibrary::CalculateTangentsForMesh(Positions, Triangles, {}, DerivedNormals, Tangents);
		if (!TestEqual(TEXT("One derived normal per vertex"), DerivedNormals.Num(), Positions.Num())) { return false; }
		double Error = 0.;
		int32 ShaftVertices = 0;
		for (int32 Index = 0; Index < Positions.Num(); ++Index)
		{
			const FProcMeshVertex& Vertex = Section.ProcVertexBuffer[Index];
			if (Vertex.Position.Z >= 50. && Vertex.Position.Z <= 190.)
			{
				++ShaftVertices;
				const FVector2D Radial = FVector2D(Vertex.Position) - Support->Center;
				if (FVector2D::DotProduct(FVector2D(DerivedNormals[Index]), Radial) <= 0. ||
					FVector::DotProduct(DerivedNormals[Index], Vertex.Normal) <= 0.)
				{
					AddError(TEXT("Shaft faces must point outwards and agree with the sculpted normals"));
					return false;
				}
				Error = FMath::Max(Error, FMath::Abs(Radial.Size() - Support->Radius));
			}
		}
		TestTrue(TEXT("The detail level includes the walking band"), ShaftVertices > 0);
		TestTrue(TEXT("Walking clearance follows the native cylinder"), Error < 10.);
	}
	Placement.AcPos.Z += .4;
	TestFalse(TEXT("A suspended placement keeps its source"), AcEarthPillars::Fit(Cell, Placement).IsSet());
	return true;
}
#endif
