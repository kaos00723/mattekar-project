#include "AcLightningBoltMesh.h"

#include "Math/UnrealMathUtility.h"

namespace
{
	struct FAcBoltRng
	{
		uint32 State = 1u;

		explicit FAcBoltRng(uint32 Seed)
			: State(Seed != 0u ? Seed : 0x6d2b79f5u)
		{
		}

		uint32 NextU32()
		{
			uint32 X = State;
			X ^= X << 13;
			X ^= X >> 17;
			X ^= X << 5;
			State = X != 0u ? X : 0x6d2b79f5u;
			return State;
		}

		float NextUnit()
		{
			return static_cast<float>(NextU32() & 0x00ffffffu) / static_cast<float>(0x01000000u);
		}

		float NextSigned()
		{
			return NextUnit() * 2.0f - 1.0f;
		}

		float Range(float MinValue, float MaxValue)
		{
			return MinValue + (MaxValue - MinValue) * NextUnit();
		}
	};

	static float GaussianPulse(float T, float Center, float Width)
	{
		const float Delta = (T - Center) / FMath::Max(Width, 0.001f);
		return FMath::Exp(-Delta * Delta);
	}

	static void SubdivideJaggedPath(const FVector& Start, const FVector& End, int32 Levels,
		float JitterScale, FAcBoltRng& Rng, TArray<FVector>& OutPoints)
	{
		OutPoints.Reset();
		OutPoints.Add(Start);
		OutPoints.Add(End);

		const FVector Axis = (End - Start).GetSafeNormal();
		FVector BasisU = FVector::CrossProduct(Axis, FMath::Abs(Axis.Z) < 0.92 ? FVector::UpVector : FVector::RightVector).GetSafeNormal();
		if (BasisU.IsNearlyZero())
		{
			BasisU = FVector::ForwardVector;
		}
		const FVector BasisV = FVector::CrossProduct(Axis, BasisU).GetSafeNormal();

		TArray<FVector> NextPoints;
		for (int32 Level = 0; Level < Levels; ++Level)
		{
			const int32 Count = OutPoints.Num();
			NextPoints.Reset(Count * 2 - 1);
			for (int32 Index = 0; Index < Count - 1; ++Index)
			{
				const FVector& A = OutPoints[Index];
				const FVector& B = OutPoints[Index + 1];
				NextPoints.Add(A);
				const float SegmentLen = static_cast<float>((B - A).Size());
				const float Disp = SegmentLen * JitterScale;
				// Slight extra kink bias on larger levels keeps bolts crisp and natural.
				const FVector Offset = BasisU * (Rng.NextSigned() * Disp) + BasisV * (Rng.NextSigned() * Disp * 0.72f);
				NextPoints.Add((A + B) * 0.5 + Offset);
			}
			NextPoints.Add(OutPoints.Last());
			Swap(OutPoints, NextPoints);
			JitterScale *= 0.86f;
		}
	}

	static void AppendRibbonPath(const TArray<FVector>& Points, const FVector& CameraLocation,
		float StartHalfWidthCm, float EndHalfWidthCm, float StartProgress, float EndProgress,
		float IntensityWeight, float RestrikeWeight, float TopFadeFrac, float BottomFadeFrac,
		FAcLightningBoltGeometry& OutGeometry)
	{
		const int32 Count = Points.Num();
		if (Count < 2)
		{
			return;
		}
		const int32 BaseVertex = OutGeometry.Vertices.Num();
		OutGeometry.Vertices.Reserve(BaseVertex + Count * 2);
		OutGeometry.UVs.Reserve(BaseVertex + Count * 2);
		OutGeometry.Colors.Reserve(BaseVertex + Count * 2);
		OutGeometry.Triangles.Reserve(OutGeometry.Triangles.Num() + (Count - 1) * 6);

		FVector LastSide = FVector::RightVector;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float T = static_cast<float>(Index) / static_cast<float>(Count - 1);
			const FVector& P = Points[Index];
			FVector Tangent;
			if (Index == 0)
			{
				Tangent = Points[1] - Points[0];
			}
			else if (Index == Count - 1)
			{
				Tangent = Points[Count - 1] - Points[Count - 2];
			}
			else
			{
				Tangent = Points[Index + 1] - Points[Index - 1];
			}
			Tangent = Tangent.GetSafeNormal();
			const FVector ToCam = (CameraLocation - P).GetSafeNormal();
			FVector Side = FVector::CrossProduct(Tangent, ToCam);
			if (Side.SizeSquared() < 1e-4)
			{
				Side = LastSide;
			}
			else
			{
				Side.Normalize();
				LastSide = Side;
			}

			const float HalfWidth = FMath::Lerp(StartHalfWidthCm, EndHalfWidthCm, T);
			const float Progress = FMath::Lerp(StartProgress, EndProgress, T);
			float EdgeFade = 1.0f;
			if (TopFadeFrac > 0.001f)
			{
				EdgeFade *= FMath::SmoothStep(0.0f, TopFadeFrac, T);
			}
			if (BottomFadeFrac > 0.001f)
			{
				EdgeFade *= FMath::SmoothStep(0.0f, BottomFadeFrac, 1.0f - T);
			}

			const FLinearColor VertexColor(IntensityWeight, RestrikeWeight, 0.0f, EdgeFade);
			OutGeometry.Vertices.Add(P - Side * HalfWidth);
			OutGeometry.Vertices.Add(P + Side * HalfWidth);
			OutGeometry.UVs.Add(FVector2D(0.0f, Progress));
			OutGeometry.UVs.Add(FVector2D(1.0f, Progress));
			OutGeometry.Colors.Add(VertexColor);
			OutGeometry.Colors.Add(VertexColor);

			if (Index > 0)
			{
				const int32 V0 = BaseVertex + (Index - 1) * 2;
				const int32 V1 = V0 + 1;
				const int32 V2 = BaseVertex + Index * 2;
				const int32 V3 = V2 + 1;
				OutGeometry.Triangles.Add(V0);
				OutGeometry.Triangles.Add(V2);
				OutGeometry.Triangles.Add(V1);
				OutGeometry.Triangles.Add(V1);
				OutGeometry.Triangles.Add(V2);
				OutGeometry.Triangles.Add(V3);
			}
		}
	}

	static void AppendImpactFlareQuad(const FVector& GroundAnchor, const FVector& CameraLocation,
		float RadiusCm, FAcLightningBoltGeometry& OutGeometry)
	{
		const FVector Center = GroundAnchor + FVector(0.0, 0.0, RadiusCm * 0.28);
		const FVector ToCam = (CameraLocation - Center).GetSafeNormal();
		FVector Right = FVector::CrossProduct(FVector::UpVector, ToCam).GetSafeNormal();
		if (Right.IsNearlyZero())
		{
			Right = FVector::RightVector;
		}
		const FVector Up = FVector::CrossProduct(ToCam, Right).GetSafeNormal();
		const int32 BaseVertex = OutGeometry.Vertices.Num();
		const FLinearColor FlareColor(1.0f, 1.0f, 1.0f, 1.0f);

		OutGeometry.Vertices.Add(Center - Right * RadiusCm - Up * RadiusCm);
		OutGeometry.Vertices.Add(Center + Right * RadiusCm - Up * RadiusCm);
		OutGeometry.Vertices.Add(Center - Right * RadiusCm + Up * RadiusCm);
		OutGeometry.Vertices.Add(Center + Right * RadiusCm + Up * RadiusCm);
		OutGeometry.UVs.Add(FVector2D(0.0f, 0.0f));
		OutGeometry.UVs.Add(FVector2D(1.0f, 0.0f));
		OutGeometry.UVs.Add(FVector2D(0.0f, 1.0f));
		OutGeometry.UVs.Add(FVector2D(1.0f, 1.0f));
		OutGeometry.Colors.Add(FlareColor);
		OutGeometry.Colors.Add(FlareColor);
		OutGeometry.Colors.Add(FlareColor);
		OutGeometry.Colors.Add(FlareColor);

		OutGeometry.Triangles.Add(BaseVertex + 0);
		OutGeometry.Triangles.Add(BaseVertex + 2);
		OutGeometry.Triangles.Add(BaseVertex + 1);
		OutGeometry.Triangles.Add(BaseVertex + 1);
		OutGeometry.Triangles.Add(BaseVertex + 2);
		OutGeometry.Triangles.Add(BaseVertex + 3);
	}
}

float AcLightningBolt::StrikeDurationSeconds(uint32 Seed, bool bReduced, EAcLightningStrikeKind Kind)
{
	if (bReduced)
	{
		return 0.34f;
	}
	FAcBoltRng Rng(Seed ^ 0x2f6e2b1u);
	return Kind == EAcLightningStrikeKind::Intracloud
		? Rng.Range(0.46f, 0.62f)
		: Rng.Range(0.42f, 0.56f);
}

float AcLightningBolt::ThunderArrivalDelaySeconds(float DistanceMeters, bool bIntracloud)
{
	const float DistUnit = FMath::Clamp((DistanceMeters - 300.0f) / 1100.0f, 0.0f, 1.0f);
	if (bIntracloud)
	{
		return 0.40f + DistUnit * 1.45f;
	}
	// Quadratic perceptual delay: close CG strikes crack right on top of the return stroke
	// (~0.12-0.65 s), while distant horizon bolts still carry a distinct 1-2 s travel beat.
	return 0.12f + DistUnit * DistUnit * 1.95f;
}

FAcLightningEnvelopeSample AcLightningBolt::EvaluateEnvelope(float ElapsedSeconds, float DurationSeconds,
	uint32 Seed, bool bReduced, EAcLightningStrikeKind Kind)
{
	FAcLightningEnvelopeSample Sample;
	if (DurationSeconds <= 0.001f || ElapsedSeconds < 0.0f || ElapsedSeconds >= DurationSeconds)
	{
		return Sample;
	}
	const float Phase = FMath::Clamp(ElapsedSeconds / DurationSeconds, 0.0f, 1.0f);

	if (bReduced)
	{
		// Single gentle non-strobing bell curve: keeps bolts and cloud glow readable while
		// eliminating rapid multi-restrike flicker for flash-sensitive players (#8958).
		const float Bell = FMath::Sin(Phase * PI);
		const float Smooth = Bell * Bell;
		Sample.BoltProgress = FMath::Clamp(Phase / 0.14f, 0.0f, 1.0f);
		Sample.CoreIntensity = Smooth * 0.42f;
		Sample.BranchIntensity = Smooth * 0.30f;
		Sample.CloudCoreIntensity = Smooth * 0.45f;
		Sample.CloudWideIntensity = Smooth * 0.40f;
		Sample.GroundFlashIntensity = Smooth * 0.35f;
		Sample.ImpactIntensity = Kind == EAcLightningStrikeKind::CloudToGround ? Smooth * 0.35f : 0.0f;
		Sample.Afterglow = FMath::SmoothStep(0.50f, 0.95f, Phase);
		return Sample;
	}

	FAcBoltRng Rng(Seed ^ 0x9e3779b9u);
	const bool bIntracloud = Kind == EAcLightningStrikeKind::Intracloud;
	const float LeaderEnd = bIntracloud ? 0.14f : 0.08f;
	Sample.BoltProgress = FMath::Clamp(Phase / LeaderEnd, 0.0f, 1.0f);

	// 1. Stepped leader dim glow -> blinding main return stroke.
	const float LeaderGlow = (Phase < LeaderEnd) ? (0.28f * Sample.BoltProgress) : 0.0f;
	const float MainStroke = GaussianPulse(Phase, LeaderEnd + 0.04f, 0.055f);

	// 2. 1 to 3 rapid secondary restrikes along the ionized main channel.
	const int32 RestrikeCount = 1 + static_cast<int32>(Rng.NextU32() % 3u);
	float RestrikeSum = 0.0f;
	float RestrikeT = LeaderEnd + 0.16f;
	for (int32 Index = 0; Index < RestrikeCount; ++Index)
	{
		const float Center = RestrikeT + Rng.Range(0.02f, 0.08f);
		const float Amp = Rng.Range(0.42f, 0.82f) * (1.0f - 0.18f * static_cast<float>(Index));
		const float Width = Rng.Range(0.026f, 0.048f);
		if (Center < 0.78f)
		{
			RestrikeSum = FMath::Max(RestrikeSum, Amp * GaussianPulse(Phase, Center, Width));
		}
		RestrikeT = Center + Rng.Range(0.09f, 0.16f);
	}

	// 3. Ionized blue-violet tail decay (keeps cloud glow lingering slightly past the hot bolt).
	const float TailDecay = (Phase > LeaderEnd)
		? 0.24f * FMath::Exp(-(Phase - LeaderEnd) * 4.4f) * FMath::SmoothStep(1.0f, 0.72f, Phase)
		: 0.0f;

	const float CoreRaw = FMath::Clamp(FMath::Max(LeaderGlow, FMath::Max(MainStroke, RestrikeSum)) + TailDecay, 0.0f, 1.25f);
	// Secondary branches blaze on the main return stroke then fade smoothly during restrikes.
	const float BranchDecay = (Phase > LeaderEnd)
		? 0.18f * FMath::Exp(-(Phase - LeaderEnd) * 6.5f) * FMath::SmoothStep(1.0f, 0.65f, Phase)
		: 0.0f;
	const float BranchRaw = FMath::Clamp(FMath::Max(LeaderGlow * 0.75f, FMath::Max(MainStroke, RestrikeSum * 0.36f)) + BranchDecay, 0.0f, 1.15f);

	// Cloud scatter smooths the crisp bolt peaks slightly so billows bloom organically.
	const float CloudTail = (Phase > LeaderEnd * 0.6f)
		? 0.34f * FMath::Exp(-(Phase - LeaderEnd * 0.6f) * 3.1f) * FMath::SmoothStep(1.0f, 0.78f, Phase)
		: 0.0f;
	const float CloudPeak = FMath::Max(MainStroke, RestrikeSum * 0.92f);

	Sample.CoreIntensity = CoreRaw;
	Sample.BranchIntensity = BranchRaw;
	Sample.CloudCoreIntensity = FMath::Clamp((CloudPeak + CloudTail) * (bIntracloud ? 1.25f : 1.05f), 0.0f, 1.35f);
	Sample.CloudWideIntensity = FMath::Clamp((CloudPeak * 0.88f + CloudTail * 1.15f) * (bIntracloud ? 1.30f : 0.95f), 0.0f, 1.35f);
	// Ground flash is stronger for cloud-to-ground strikes and softer for high intracloud sheets.
	Sample.GroundFlashIntensity = FMath::Clamp(
		(FMath::Max(MainStroke, RestrikeSum * 0.80f) + TailDecay * 0.5f) * (bIntracloud ? 0.45f : 1.0f),
		0.0f, 1.0f);
	Sample.ImpactIntensity = bIntracloud
		? 0.0f
		: FMath::Clamp(FMath::Max(MainStroke, RestrikeSum * 0.85f), 0.0f, 1.2f);
	Sample.Afterglow = FMath::SmoothStep(0.32f, 0.88f, Phase);
	return Sample;
}

void AcLightningBolt::BuildBoltGeometry(const FVector& CloudAnchor, const FVector& EndAnchor,
	const FVector& CameraLocation, EAcLightningStrikeKind Kind, uint32 Seed,
	FAcLightningBoltGeometry& OutGeometry)
{
	OutGeometry.Vertices.Reset();
	OutGeometry.Triangles.Reset();
	OutGeometry.UVs.Reset();
	OutGeometry.Colors.Reset();

	FAcBoltRng Rng(Seed ^ 0x85ebca6bu);
	const FVector MidPoint = (CloudAnchor + EndAnchor) * 0.5;
	const float DistanceCm = static_cast<float>((MidPoint - CameraLocation).Size());
	// Scale ribbon width proportionally with distance so the shader's blazing inner plasma core
	// (~21% of half-width) stays ~1.5-2 px crisp at both 4 km mid-range and 12 km horizon strikes.
	const float BaseHalfWidthCm = FMath::Clamp(DistanceCm * 0.0072f, 480.0f, 11500.0f);

	TArray<FVector> MainPath;
	if (Kind == EAcLightningStrikeKind::CloudToGround)
	{
		SubdivideJaggedPath(CloudAnchor, EndAnchor, 5, 0.21f, Rng, MainPath);
		// Generous top fade (24%) softens the bolt's emergence out of the glowing storm cloud belly.
		AppendRibbonPath(MainPath, CameraLocation, BaseHalfWidthCm * 1.15f, BaseHalfWidthCm * 0.72f,
			0.0f, 1.0f, 1.0f, 1.0f, 0.24f, 0.0f, OutGeometry);

		const int32 MainCount = MainPath.Num();
		const double TotalDropCm = FMath::Max(25000.0, CloudAnchor.Z - EndAnchor.Z);
		const int32 PrimaryBranchCount = 4 + static_cast<int32>(Rng.NextU32() % 4u);
		const FVector ToCam = (CameraLocation - MidPoint).GetSafeNormal();
		FVector CamRight = FVector::CrossProduct(FVector::UpVector, ToCam).GetSafeNormal();
		if (CamRight.IsNearlyZero())
		{
			CamRight = FVector::RightVector;
		}
		const FVector CamForward = FVector::CrossProduct(CamRight, FVector::UpVector).GetSafeNormal();

		TArray<FVector> BranchPath;
		TArray<FVector> TwigPath;
		for (int32 BranchIdx = 0; BranchIdx < PrimaryBranchCount; ++BranchIdx)
		{
			const float StartFrac = Rng.Range(0.20f, 0.74f);
			const int32 AnchorIdx = FMath::Clamp(FMath::RoundToInt(StartFrac * static_cast<float>(MainCount - 1)), 2, MainCount - 3);
			const FVector BranchStart = MainPath[AnchorIdx];
			const double RemainingDrop = FMath::Max(15000.0, BranchStart.Z - EndAnchor.Z);
			const float BranchDropFrac = Rng.Range(0.30f, 0.64f);
			const float SideSign = ((BranchIdx & 1) == 0 ? 1.0f : -1.0f) * (Rng.NextUnit() < 0.85f ? 1.0f : -1.0f);
			const double LateralSpread = RemainingDrop * Rng.Range(0.40f, 0.86f) * SideSign;
			const double DepthSpread = RemainingDrop * Rng.Range(-0.28f, 0.28f);
			const FVector BranchEnd = BranchStart
				+ CamRight * LateralSpread
				+ CamForward * DepthSpread
				- FVector(0.0, 0.0, RemainingDrop * BranchDropFrac);

			SubdivideJaggedPath(BranchStart, BranchEnd, 4, 0.24f, Rng, BranchPath);
			const float EndProgress = FMath::Clamp(StartFrac + BranchDropFrac * (1.0f - StartFrac), StartFrac + 0.08f, 1.0f);
			const float BranchWidth = BaseHalfWidthCm * Rng.Range(0.52f, 0.72f);
			AppendRibbonPath(BranchPath, CameraLocation, BranchWidth, BranchWidth * 0.22f,
				StartFrac, EndProgress, Rng.Range(0.58f, 0.78f), 0.18f, 0.0f, 0.28f, OutGeometry);

			// Add 1-2 fine twigs off longer primary forks for authentic natural branching.
			if (RemainingDrop > TotalDropCm * 0.22 && BranchPath.Num() >= 5)
			{
				const int32 TwigCount = 1 + static_cast<int32>(Rng.NextU32() % 2u);
				for (int32 TwigIdx = 0; TwigIdx < TwigCount; ++TwigIdx)
				{
					const float TwigFrac = Rng.Range(0.28f, 0.68f);
					const int32 TwigAnchor = FMath::Clamp(FMath::RoundToInt(TwigFrac * static_cast<float>(BranchPath.Num() - 1)), 1, BranchPath.Num() - 2);
					const FVector TwigStart = BranchPath[TwigAnchor];
					const double TwigLen = (BranchEnd - BranchStart).Size() * Rng.Range(0.32f, 0.56f);
					const float TwigSign = (TwigIdx & 1) == 0 ? SideSign : -SideSign;
					const FVector TwigEnd = TwigStart
						+ CamRight * (TwigLen * 0.65 * TwigSign)
						+ CamForward * (TwigLen * Rng.Range(-0.25f, 0.25f))
						- FVector(0.0, 0.0, TwigLen * Rng.Range(0.55f, 0.85f));
					SubdivideJaggedPath(TwigStart, TwigEnd, 3, 0.25f, Rng, TwigPath);
					const float TwigStartProg = FMath::Lerp(StartFrac, EndProgress, TwigFrac);
					const float TwigEndProg = FMath::Clamp(TwigStartProg + 0.20f, TwigStartProg + 0.05f, 1.0f);
					AppendRibbonPath(TwigPath, CameraLocation, BranchWidth * 0.52f, BranchWidth * 0.14f,
						TwigStartProg, TwigEndProg, Rng.Range(0.36f, 0.52f), 0.0f, 0.0f, 0.35f, OutGeometry);
				}
			}
		}

		// Touchdown impact flare quad right at the ground/water contact point.
		AppendImpactFlareQuad(EndAnchor, CameraLocation, BaseHalfWidthCm * 3.0f, OutGeometry);
		return;
	}

	// Intracloud / spider lightning: wide crawling channels along the underside of the storm deck.
	SubdivideJaggedPath(CloudAnchor, EndAnchor, 5, 0.22f, Rng, MainPath);
	AppendRibbonPath(MainPath, CameraLocation, BaseHalfWidthCm * 1.05f, BaseHalfWidthCm * 0.50f,
		0.0f, 1.0f, 0.95f, 1.0f, 0.16f, 0.22f, OutGeometry);

	const FVector Span = EndAnchor - CloudAnchor;
	const double SpanLen = FMath::Max(60000.0, Span.Size());
	const FVector Axis = Span.GetSafeNormal();
	FVector Perp = FVector::CrossProduct(Axis, FVector::UpVector).GetSafeNormal();
	if (Perp.IsNearlyZero())
	{
		Perp = FVector::RightVector;
	}

	const int32 SpiderArms = 3 + static_cast<int32>(Rng.NextU32() % 3u);
	TArray<FVector> ArmPath;
	for (int32 ArmIdx = 0; ArmIdx < SpiderArms; ++ArmIdx)
	{
		const float StartFrac = Rng.Range(0.12f, 0.78f);
		const int32 AnchorIdx = FMath::Clamp(FMath::RoundToInt(StartFrac * static_cast<float>(MainPath.Num() - 1)), 1, MainPath.Num() - 2);
		const FVector ArmStart = MainPath[AnchorIdx];
		const float SideSign = (ArmIdx & 1) == 0 ? 1.0f : -1.0f;
		const double ArmLen = SpanLen * Rng.Range(0.32f, 0.68f);
		const FVector ArmEnd = ArmStart
			+ Axis * (ArmLen * Rng.Range(0.35f, 0.75f))
			+ Perp * (ArmLen * Rng.Range(0.35f, 0.72f) * SideSign)
			+ FVector(0.0, 0.0, ArmLen * Rng.Range(-0.22f, 0.12f));
		SubdivideJaggedPath(ArmStart, ArmEnd, 4, 0.24f, Rng, ArmPath);
		const float EndProg = FMath::Clamp(StartFrac + Rng.Range(0.22f, 0.45f), StartFrac + 0.08f, 1.0f);
		const float ArmWidth = BaseHalfWidthCm * Rng.Range(0.45f, 0.68f);
		AppendRibbonPath(ArmPath, CameraLocation, ArmWidth, ArmWidth * 0.18f,
			StartFrac, EndProg, Rng.Range(0.50f, 0.72f), 0.30f, 0.0f, 0.30f, OutGeometry);
	}
}
