#include "AcHorizonFill.h"
#include "AcRainCurtains.h"
#include "AcRainbow.h"
#include "AcGroundWindWisps.h"
#include "Util/AcWeatherMath.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcHorizonFillRingTest,
	"Mattekar.Weather.HorizonFill.RingFacesView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcHorizonFillRingTest::RunTest(const FString&)
{
	// #4730: the ring stands around the view at its radius, every triangle facing it. UE's front face is where
	// (B - A) x (C - A) points away from the viewer (the far terrain's ground test holds the same rule), so for a
	// viewer at the centre it points outward; then the ring draws under a one-sided material too.
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	constexpr double RadiusCm = 470000.0;
	UAcHorizonFill::BuildRing(RadiusCm, Verts, Tris, Normals);
	if (!TestTrue(TEXT("the ring has triangles"), Tris.Num() >= 3 && Tris.Num() % 3 == 0))
	{
		return false;
	}
	int32 FacingAway = 0;
	for (int32 Index = 0; Index < Tris.Num(); Index += 3)
	{
		const FVector& A = Verts[Tris[Index]];
		const FVector& B = Verts[Tris[Index + 1]];
		const FVector& C = Verts[Tris[Index + 2]];
		const FVector Centroid = (A + B + C) / 3.0;
		const FVector Outward(Centroid.X, Centroid.Y, 0.0);
		if (FVector::DotProduct(FVector::CrossProduct(B - A, C - A), Outward) <= 0.0)
		{
			++FacingAway;
		}
	}
	TestEqual(TEXT("every triangle faces the view at the centre"), FacingAway, 0);
	TestTrue(TEXT("the normals point at the view"), FVector::DotProduct(Normals[0], Verts[0]) < 0.0);
	// The radius is in the vertices: a unit ring scaled up by the component never drew.
	TestEqual(TEXT("the ring stands at its radius"), FVector2D(Verts[0]).Size(), RadiusCm, 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRainCurtainsShellsTest,
	"Mattekar.Weather.RainCurtains.ShellGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRainCurtainsShellsTest::RunTest(const FString&)
{
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	constexpr double CloudBottomCm = 240000.0;
	UAcRainCurtains::BuildCurtainCards(FVector2D(10000.0, -20000.0), FVector2D(50000.0, 30000.0),
		FVector2D(0.8, 0.6), CloudBottomCm, Verts, Tris, Normals, UVs, Colors);
	if (!TestTrue(TEXT("rain curtains build billboard sheet triangles"), Tris.Num() > 0 && (Tris.Num() % 6) == 0))
	{
		return false;
	}
	TestEqual(TEXT("normals match vertex count"), Normals.Num(), Verts.Num());
	TestEqual(TEXT("UVs match vertex count"), UVs.Num(), Verts.Num());
	TestEqual(TEXT("vertex colors match vertex count"), Colors.Num(), Verts.Num());

	int32 ActiveCards = 0;
	int32 FacingAway = 0;
	double PrevDistSq = 1e30;
	bool bSortedFarToNear = true;
	double MinZ = 1e30;
	double MaxZ = -1e30;
	for (int32 CardIdx = 0; CardIdx < Verts.Num() / 4; ++CardIdx)
	{
		const int32 V0 = CardIdx * 4;
		if (Colors[V0].R <= 0.0f)
		{
			continue;
		}
		++ActiveCards;
		const FVector Center = (Verts[V0] + Verts[V0 + 1] + Verts[V0 + 2] + Verts[V0 + 3]) * 0.25;
		const double DistSq = FVector2D(Center.X, Center.Y).SizeSquared();
		if (DistSq > PrevDistSq + 1.0)
		{
			bSortedFarToNear = false;
		}
		PrevDistSq = DistSq;
		for (int32 K = 0; K < 4; ++K)
		{
			MinZ = FMath::Min(MinZ, Verts[V0 + K].Z);
			MaxZ = FMath::Max(MaxZ, Verts[V0 + K].Z);
		}
		const FVector Outward(Center.X, Center.Y, 0.0);
		for (int32 Tri = 0; Tri < 2; ++Tri)
		{
			const int32 T0 = CardIdx * 6 + Tri * 3;
			const FVector& A = Verts[Tris[T0]];
			const FVector& B = Verts[Tris[T0 + 1]];
			const FVector& C = Verts[Tris[T0 + 2]];
			if (FVector::DotProduct(FVector::CrossProduct(B - A, C - A), Outward) <= 0.0)
			{
				++FacingAway;
			}
		}
	}
	TestTrue(TEXT("rain curtains populate active billboard cards around the viewer"), ActiveCards >= 12);
	TestTrue(TEXT("active curtain cards are sorted far-to-near"), bSortedFarToNear);
	TestEqual(TEXT("all active curtain triangles face inward toward the viewer"), FacingAway, 0);
	TestEqual(TEXT("curtain bottoms seat cleanly at sea level (never below translucent ocean)"), MinZ, 0.0, 0.1);
	TestTrue(TEXT("curtain tops tuck above the volumetric cloud base"), MaxZ > CloudBottomCm);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcRainbowGatingAndGeometryTest,
	"Mattekar.Weather.Rainbow.GatingAndGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcRainbowGatingAndGeometryTest::RunTest(const FString&)
{
	// 1. Physical elevation, night, moisture, and secondary bow gating (#9068).
	TestEqual(TEXT("rainbow hidden below horizon"), AcWeatherMath::RainbowElevationWeight(-0.1f), 0.0f);
	TestEqual(TEXT("rainbow hidden at high noon (>42 deg)"), AcWeatherMath::RainbowElevationWeight(0.70f), 0.0f);
	TestEqual(TEXT("rainbow peaks at mid-low sun (~17 deg)"), AcWeatherMath::RainbowElevationWeight(0.30f), 1.0f);
	TestTrue(TEXT("rainbow fades down toward 40 deg sun"),
		AcWeatherMath::RainbowElevationWeight(0.60f) > 0.0f &&
		AcWeatherMath::RainbowElevationWeight(0.60f) < AcWeatherMath::RainbowElevationWeight(0.30f));

	TestEqual(TEXT("no rainbow at night even during rain"),
		AcWeatherMath::RainbowBaseStrength(0.30f, 1.0f, 0.6f, 0.5f, false, -1.0f), 0.0f);
	TestEqual(TEXT("no rainbow in dry clear air"),
		AcWeatherMath::RainbowBaseStrength(0.30f, 0.0f, 0.0f, 0.0f, false, -1.0f), 0.0f);
	const float PassingShower = AcWeatherMath::RainbowBaseStrength(0.30f, 0.0f, 0.50f, 0.0f, false, -1.0f);
	const float HeavyStorm = AcWeatherMath::RainbowBaseStrength(0.30f, 0.0f, 1.0f, 0.0f, true, -1.0f);
	const float ClearingTail = AcWeatherMath::RainbowBaseStrength(0.30f, 0.0f, 0.0f, 0.75f, false, -1.0f);
	TestTrue(TEXT("passing warm shower earns strong rainbow"), PassingShower > 0.8f);
	TestTrue(TEXT("heavy storm suppresses bow relative to passing shower"), HeavyStorm < PassingShower);
	TestTrue(TEXT("post-rain clearing tail sustains rainbow"), ClearingTail > 0.7f);
	TestEqual(TEXT("forced rainbow overrides dry air at low sun"),
		AcWeatherMath::RainbowBaseStrength(0.30f, 0.0f, 0.0f, 0.0f, false, 0.9f), 0.9f, 0.001f);
	TestEqual(TEXT("forced rainbow still obeys >42 deg horizon geometry"),
		AcWeatherMath::RainbowBaseStrength(0.75f, 0.0f, 0.0f, 0.0f, false, 1.0f), 0.0f);
	TestEqual(TEXT("faint rainbow stays single"), AcWeatherMath::RainbowSecondaryWeight(0.25f), 0.0f);
	TestTrue(TEXT("strong rainbow earns faint secondary bow"), AcWeatherMath::RainbowSecondaryWeight(0.85f) > 0.95f);

	// 2. Spherical-annulus dome geometry: radius, 34..56 deg cone span, inward front-face winding.
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	UAcRainbow::BuildRainbowDome(UAcRainbow::DomeRadiusCm, Verts, Tris, Normals, UVs);
	TestTrue(TEXT("rainbow dome emits vertices"), Verts.Num() > 100);
	TestTrue(TEXT("rainbow dome emits triangles"), Tris.Num() > 300 && (Tris.Num() % 3) == 0);

	double MinAngleDeg = 180.0;
	double MaxAngleDeg = 0.0;
	int32 BadRadius = 0;
	for (const FVector& V : Verts)
	{
		const double Len = V.Size();
		if (FMath::Abs(Len - UAcRainbow::DomeRadiusCm) > 1.0)
		{
			++BadRadius;
		}
		const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(V.X / Len, -1.0, 1.0)));
		MinAngleDeg = FMath::Min(MinAngleDeg, AngleDeg);
		MaxAngleDeg = FMath::Max(MaxAngleDeg, AngleDeg);
	}
	TestEqual(TEXT("all dome vertices lie on DomeRadiusCm"), BadRadius, 0);
	TestEqual(TEXT("inner cone edge matches MinConeAngleDeg"), MinAngleDeg, static_cast<double>(UAcRainbow::MinConeAngleDeg), 0.05);
	TestEqual(TEXT("outer cone edge matches MaxConeAngleDeg"), MaxAngleDeg, static_cast<double>(UAcRainbow::MaxConeAngleDeg), 0.05);

	int32 FacingAway = 0;
	for (int32 T = 0; T < Tris.Num(); T += 3)
	{
		const FVector& A = Verts[Tris[T]];
		const FVector& B = Verts[Tris[T + 1]];
		const FVector& C = Verts[Tris[T + 2]];
		const FVector Outward = (A + B + C) / 3.0;
		if (FVector::DotProduct(FVector::CrossProduct(B - A, C - A), Outward) <= 0.0)
		{
			++FacingAway;
		}
	}
	TestEqual(TEXT("all dome triangles face inward toward camera"), FacingAway, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAcGroundWindWispsGeometryTest,
	"Mattekar.Weather.GroundWindWisps.TerrainHuggingGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAcGroundWindWispsGeometryTest::RunTest(const FString&)
{
	// Synthetic sloped biome border:
	// - X < -5000: ocean sea level (Z = 0, None)
	// - Y > 2200: lush oasis grass strip (elevated, Source = None)
	// - X >= 0: snow slope (Source = Snow)
	// - -5000 <= X < 0: desert sand dunes (Source = Sand)
	const auto SlopeTerrain = [](double UeX, double UeY, double& OutUeGroundZ, double& OutAbsGroundZ,
		EAcGroundWispSource& OutSource) -> bool
	{
		if (UeX < -5000.0)
		{
			OutAbsGroundZ = 0.0;
			OutUeGroundZ = 0.0;
			OutSource = EAcGroundWispSource::None;
			return true;
		}
		const double Z = 500.0 + UeX * 0.08 + UeY * 0.03;
		OutAbsGroundZ = Z;
		OutUeGroundZ = Z;
		if (UeY > 2200.0)
		{
			OutSource = EAcGroundWispSource::None;
		}
		else
		{
			OutSource = UeX >= 0.0 ? EAcGroundWispSource::Snow : EAcGroundWispSource::Sand;
		}
		return true;
	};

	const FVector PlayerPos(0.0, 0.0, 500.0);
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	const auto OpenAir = [](const FVector*, const FVector*, int32 Count, float* OutScale)
	{
		for (int32 S = 0; S < Count; ++S)
		{
			OutScale[S] = 1.0f;
		}
	};
	UAcGroundWindWisps::BuildWispRibbons(PlayerPos, FVector2D::ZeroVector, FVector2D(1.0, 0.0), 0.9f, 0.85f, 0.95f,
		SlopeTerrain, OpenAir, Verts, Tris, Normals, UVs, Colors);

	TestEqual(TEXT("fixed vertex count for zero-reallocation updates"), Verts.Num(),
		UAcGroundWindWisps::MaxRibbons * UAcGroundWindWisps::VertsPerRibbon);
	TestEqual(TEXT("fixed index count"), Tris.Num(),
		UAcGroundWindWisps::MaxRibbons * UAcGroundWindWisps::TrisPerRibbon * 3);

	int32 SnowRibbons = 0;
	int32 SandRibbons = 0;
	int32 IneligibleViolations = 0;
	int32 BadSlopeFollow = 0;
	double PrevDistSq = DBL_MAX;
	bool bSortedFarToNear = true;
	const int32 MidStation = UAcGroundWindWisps::StationsPerRibbon / 2;
	for (int32 R = 0; R < UAcGroundWindWisps::MaxRibbons; ++R)
	{
		const int32 V0 = R * UAcGroundWindWisps::VertsPerRibbon;
		if (Colors[V0].R <= 0.0f)
		{
			continue;
		}
		if (Colors[V0].B > 0.5f)
		{
			++SandRibbons;
		}
		else
		{
			++SnowRibbons;
		}
		const FVector MidBottom = Verts[V0 + MidStation * 2];
		const double DistSq = FVector2D(MidBottom.X, MidBottom.Y).SizeSquared();
		if (DistSq > PrevDistSq + 1.0)
		{
			bSortedFarToNear = false;
		}
		PrevDistSq = DistSq;
		for (int32 S = 0; S < UAcGroundWindWisps::StationsPerRibbon; ++S)
		{
			const FVector Bottom = Verts[V0 + S * 2];
			const FVector Top = Verts[V0 + S * 2 + 1];
			const double BottomX = PlayerPos.X + Bottom.X;
			const double BottomY = PlayerPos.Y + Bottom.Y;
			const double TopX = PlayerPos.X + Top.X;
			const double TopY = PlayerPos.Y + Top.Y;
			if (BottomX < -5000.0 || BottomY > 2200.0 || TopX < -5000.0 || TopY > 2200.0)
			{
				++IneligibleViolations;
			}
			const double ExpectedBottomZ = (500.0 + BottomX * 0.08 + BottomY * 0.03) - PlayerPos.Z + 8.0;
			const double ExpectedTopGroundZ = (500.0 + TopX * 0.08 + TopY * 0.03) - PlayerPos.Z;
			if (FMath::Abs(Bottom.Z - ExpectedBottomZ) > 0.5 || Top.Z <= ExpectedTopGroundZ + 20.0)
			{
				++BadSlopeFollow;
			}
		}
	}
	TestTrue(TEXT("populates snow spindrift ribbons on snow terrain"), SnowRibbons >= 4);
	TestTrue(TEXT("populates sand wisp ribbons on desert sand terrain"), SandRibbons >= 4);
	TestTrue(TEXT("active ribbons are sorted far-to-near"), bSortedFarToNear);
	TestEqual(TEXT("skips ocean and oasis grass completely on both ribbon edges"), IneligibleViolations, 0);
	TestEqual(TEXT("every ribbon station conforms both bottom and top edges to constant terrain slope"), BadSlopeFollow, 0);

	// Verify V-valley crease smoothing bridges above a sharp valley trough without dipping underground.
	const auto ValleyTerrain = [](double UeX, double UeY, double& OutUeGroundZ, double& OutAbsGroundZ,
		EAcGroundWispSource& OutSource) -> bool
	{
		const double Z = 500.0 + FMath::Abs(UeX) * 0.30;
		OutAbsGroundZ = Z;
		OutUeGroundZ = Z;
		OutSource = EAcGroundWispSource::Sand;
		return true;
	};
	UAcGroundWindWisps::BuildWispRibbons(PlayerPos, FVector2D::ZeroVector, FVector2D(1.0, 0.0), 0.9f, 0.0f, 1.0f,
		ValleyTerrain, OpenAir, Verts, Tris, Normals, UVs, Colors);
	int32 SmoothedCrossing = 0;
	int32 UndergroundClip = 0;
	for (int32 R = 0; R < UAcGroundWindWisps::MaxRibbons; ++R)
	{
		const int32 V0 = R * UAcGroundWindWisps::VertsPerRibbon;
		if (Colors[V0].R <= 0.0f)
		{
			continue;
		}
		for (int32 S = 0; S < UAcGroundWindWisps::StationsPerRibbon; ++S)
		{
			const FVector Bottom = Verts[V0 + S * 2];
			const double RawRelZ = FMath::Abs(PlayerPos.X + Bottom.X) * 0.30;
			if (Bottom.Z < RawRelZ + 7.5)
			{
				++UndergroundClip;
			}
			if (FMath::Abs(PlayerPos.X + Bottom.X) < 350.0 && Bottom.Z > RawRelZ + 12.0)
			{
				++SmoothedCrossing;
			}
		}
	}
	TestEqual(TEXT("crease smoothing never clips below raw terrain"), UndergroundClip, 0);
	TestTrue(TEXT("ribbons crossing a sharp V-valley lift smoothly across the crease"), SmoothedCrossing > 0);

	// Verify wall & building obstacle masking stops ribbons cleanly at walls without piercing interiors.
	{
		constexpr int32 N = UAcGroundWindWisps::StationsPerRibbon;
		const float IntoBuildingSky[N] = { 1, 1, 1, 1, 1, 0, 0, 0, 0 };
		const bool NoCross[N] = {};
		bool WallAt4[N - 1] = {};
		WallAt4[4] = true;
		float Scale[N] = {};
		UAcGroundWindWisps::ApplyObstacleMask(N, IntoBuildingSky, NoCross, WallAt4, Scale);
		TestEqual(TEXT("upwind open stations remain active approaching a building wall"), Scale[2], 1.0f);
		TestEqual(TEXT("station right before wall face fades to zero"), Scale[4], 0.0f);
		TestEqual(TEXT("stations inside building stay zero"), Scale[6], 0.0f);

		const float AllOpenSky[N] = { 1, 1, 1, 1, 1, 1, 1, 1, 1 };
		UAcGroundWindWisps::ApplyObstacleMask(N, AllOpenSky, NoCross, WallAt4, Scale);
		TestEqual(TEXT("upwind of freestanding town wall remains active"), Scale[2], 1.0f);
		TestEqual(TEXT("freestanding wall face zeroes"), Scale[4], 0.0f);
		TestEqual(TEXT("downwind lee shadow of freestanding wall stays zero"), Scale[7], 0.0f);

		const float OutOfBuildingSky[N] = { 0, 0, 0, 1, 1, 1, 1, 1, 1 };
		bool WallAt2[N - 1] = {};
		WallAt2[2] = true;
		UAcGroundWindWisps::ApplyObstacleMask(N, OutOfBuildingSky, NoCross, WallAt2, Scale);
		TestEqual(TEXT("interior upwind stations stay zero"), Scale[1], 0.0f);
		TestEqual(TEXT("outer lee wall face zeroes"), Scale[3], 0.0f);
		TestEqual(TEXT("open air past lee wall stays active"), Scale[6], 1.0f);

		bool CrossAt3[N] = {};
		CrossAt3[3] = true;
		const bool NoSeg[N - 1] = {};
		UAcGroundWindWisps::ApplyObstacleMask(N, AllOpenSky, CrossAt3, NoSeg, Scale);
		TestEqual(TEXT("parallel wall crossing ribbon width zeroes that station"), Scale[3], 0.0f);
		TestEqual(TEXT("unaffected neighbor stations stay active"), Scale[5], 1.0f);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
