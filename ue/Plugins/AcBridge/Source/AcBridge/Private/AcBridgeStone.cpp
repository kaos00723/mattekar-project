#include "AcDarkChamber.h"

#include "AcEnvCellPatch.h"
#include "AcExcavatedPassageMesh.h"
#include "ProceduralMeshComponent.h"

namespace
{
struct FBridgeFace
{
	FVector Span = FVector::ZeroVector;
	FVector Across = FVector::ZeroVector;
	double Left = 0.;
	double Right = 0.;
	bool bDeck = false;
	bool bSide = false;
};
}

// Each piece is built in its own cell. Recover the same axes from the long
// deck edge, the face of the bank or the rise of the arch respectively.
static FBridgeFace MeasureBridgeFace(const FVector& Host, TConstArrayView<FVector> Points)
{
	FBridgeFace Face;
	Face.bDeck = Host.Z > .99;
	Face.bSide = FMath::IsNearlyZero(Host.Z, .001);
	FVector Axis = Host;
	if (Face.bDeck)
	{
		Axis = FVector::ZeroVector;
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FVector Edge = Points[(Index + 1) % Points.Num()] - Points[Index];
			if (Edge.SizeSquared2D() > Axis.SizeSquared2D()) { Axis = Edge; }
		}
	}
	else if (Face.bSide)
	{
		Axis = FVector::CrossProduct(Host, FVector::UpVector);
	}
	Face.Span = Axis.GetSafeNormal2D();
	if (Face.Span.X < -.01 || (FMath::Abs(Face.Span.X) < .01 && Face.Span.Y < 0.)) { Face.Span *= -1.; }
	Face.Across = FVector::CrossProduct(FVector::UpVector, Face.Span);
	Face.Left = Face.Right = FVector::DotProduct(Points[0], Face.Across);
	for (const FVector& Point : Points)
	{
		const double Width = FVector::DotProduct(Point, Face.Across);
		Face.Left = FMath::Min(Face.Left, Width);
		Face.Right = FMath::Max(Face.Right, Width);
	}
	return Face;
}

static void WeatherBridge(const FBridgeFace& Face, const FVector& P, const FVector& Host,
	const FTransform& Frame, FProcMeshVertex& Vertex)
{
	const double Run = FVector::DotProduct(P, Face.Span);
	const double Width = FVector::DotProduct(P, Face.Across);
	const bool bRight = Width > (Face.Left + Face.Right) * .5;
	const FVector Out = Face.bSide ? Host : bRight ? Face.Across : -Face.Across;
	const double Inset = Face.bSide ? 0. : FMath::Min(Width - Face.Left, Face.Right - Width);
	const double End = 500. - FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y));
	const double Free = FMath::SmoothStep(0., 59., End) * FMath::SmoothStep(0., 54., P.Z);
	const FVector Room = Frame.TransformPosition(P);
	const double Grain = FMath::PerlinNoise3D(Room / 61.);
	const double Flake = FMath::PerlinNoise3D(Room / 24.);
	const double Break = FMath::PerlinNoise3D(Room / 133.);
	const double Cut = Grain + .48 * Flake + .72 * Break;

	// The two retail profiles are inscribed in half ellipses with the same
	// five metre rise. Ease the eight chords onto that curve on both faces.
	const double Radius = FMath::Abs(Face.Span.X * Face.Span.Y) > .25 ? 160. : 400.;
	const double Angle = FMath::Atan2(Run / Radius, P.Z / 500.);
	const double Arc = UE_DOUBLE_PI / 8.;
	const double Chord = FMath::Cos(Arc * .5) / FMath::Cos(FMath::Fmod(FMath::Abs(Angle), Arc) - Arc * .5);
	const double Radial = FMath::Sqrt(FMath::Square(Run / Radius) + FMath::Square(P.Z / 500.));
	const double Distance = (Radial - Chord) * Radius;
	const double Reveal = 1. - FMath::SmoothStep(0., 29., FMath::Abs(Distance));
	const FVector RadialAxis = Face.Span * (Radius * FMath::Sin(Angle)) + FVector::UpVector * (500. * FMath::Cos(Angle));
	const FVector IntoArch = -(Face.Span * (Run / FMath::Square(Radius)) + FVector::UpVector * (P.Z / 250000.)).GetSafeNormal();
	const double Rim = 1. - FMath::SmoothStep(0., 27., Inset);
	const double Top = 1. - FMath::SmoothStep(0., 38., 600. - P.Z);
	const double Shoulder = 1. - FMath::SmoothStep(0., 68. + 22. * Grain, Inset);
	const double Turn = Rim * Free;
	const double Crest = FMath::Clamp(7. + 13. * Cut, 1., 16.);
	FVector Offset = Out * (Shoulder * (9. + 14. * Cut) - Rim * (Top * 8. + Reveal * 7.));
	Offset += FVector::UpVector * (Top * (Shoulder * Crest - 4. * Rim + 1.1 * Grain));
	if (!Face.bDeck)
	{
		Offset += Reveal * (RadialAxis * (1. - Chord) + IntoArch * (2. + 6. * Cut - 7. * Rim));
	}
	Vertex.Position += Free * Offset;

	// Roll the lighting around both cut edges. Wrap the underside's stone
	// continuously from foot to foot instead of switching projection at the crown.
	FVector Normal = Vertex.Normal;
	if (Face.bDeck)
	{
		Normal += Out * (.82 * Turn);
		Vertex.Color.G = FMath::RoundToInt(FMath::Lerp(static_cast<double>(Vertex.Color.G),
			88. + 24. * FMath::SmoothStep(0., 43., Inset), Shoulder * Free));
	}
	else if (Face.bSide)
	{
		Normal += Free * (FVector::UpVector * Top + IntoArch * Reveal);
		Vertex.Color.G = FMath::RoundToInt(32. + 54. * Top);
		Vertex.Color.A = FMath::RoundToInt(255. * FMath::Clamp(.68 + .36 * Cut + .22 * Reveal, .1, 1.));
	}
	else
	{
		Normal = IntoArch + Out * Turn;
		Vertex.UV0 = FVector2D(Width, Angle * .5 * (Radius + 500.)) / 100.;
		Vertex.Color.R = 0;
		Vertex.Color.A = FMath::RoundToInt(255. * FMath::Clamp(.67 + .39 * Cut, .1, 1.));
	}
	Vertex.Normal = Normal.GetSafeNormal();
	Vertex.Tangent = FProcMeshTangent(AcEnvCellPatch::Along(Vertex.Normal), false);
}

void AcDarkChamber::AddBridgePanel(TArray<FProcMeshSection>& Levels, const TArray<FVector>& Points,
	const FVector& Host, const FTransform& Frame, TFunctionRef<FProcMeshVertex(const FVector&)> MakeVertex)
{
	const FBridgeFace Face = MeasureBridgeFace(Host, Points);
	AcExcavatedPassageMesh::AddChamberPanel(Levels, Points, Face.bDeck ? 14. : 19., 12., [&](const FVector& Local)
	{
		FProcMeshVertex Vertex = MakeVertex(Local);
		WeatherBridge(Face, Local, Host, Frame, Vertex);
		return Vertex;
	});
}
