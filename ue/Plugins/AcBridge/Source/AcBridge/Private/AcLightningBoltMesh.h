#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"

enum class EAcLightningStrikeKind : uint8
{
	CloudToGround = 0,
	Intracloud = 1,
};

struct FAcLightningEnvelopeSample
{
	float CoreIntensity = 0.0f;
	float BranchIntensity = 0.0f;
	float CloudCoreIntensity = 0.0f;
	float CloudWideIntensity = 0.0f;
	float GroundFlashIntensity = 0.0f;
	float BoltProgress = 1.0f;
	float Afterglow = 0.0f;
	float ImpactIntensity = 0.0f;
};

struct FAcLightningBoltGeometry
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
};

namespace AcLightningBolt
{
	/** Deterministic strike duration in seconds (longer for multi-restrike full flashes). */
	float StrikeDurationSeconds(uint32 Seed, bool bReduced, EAcLightningStrikeKind Kind);

	/**
	 * Perceptual thunder arrival delay in seconds matched to visual strike distance and kind:
	 * close CG bolts crack almost immediately (~0.12-0.65 s while the bolt is still blazing),
	 * far horizon CG bolts roll in after ~0.8-2.1 s, and intracloud sheets follow in ~0.4-1.85 s.
	 */
	float ThunderArrivalDelaySeconds(float DistanceMeters, bool bIntracloud);

	/**
	 * Evaluate the stepped-leader, return-stroke, multi-restrike flicker, and ionized afterglow
	 * curves for one strike at ElapsedSeconds in [0, DurationSeconds].
	 * With bReduced=true, returns a single smooth non-strobing bell envelope.
	 */
	FAcLightningEnvelopeSample EvaluateEnvelope(float ElapsedSeconds, float DurationSeconds,
		uint32 Seed, bool bReduced, EAcLightningStrikeKind Kind);

	/**
	 * Build camera-facing ribbon quads for a procedural branching lightning bolt.
	 * CloudToGround plunges from CloudAnchor to EndAnchor with tapered downward forks and a
	 * ground-impact flare quad; Intracloud builds horizontal/diagonal spider channels across
	 * the storm deck between CloudAnchor and EndAnchor.
	 *
	 * Vertex encoding for M_AcLightningBolt:
	 *   UV0.x = ribbon cross coordinate [0..1] (0.5 = spine)
	 *   UV0.y = progression from cloud origin [0..1]
	 *   Color.R = branch intensity weight (1.0 trunk -> 0.38 fine twig)
	 *   Color.G = restrike channel participation (1.0 main channel, 0.0 outer branches)
	 *   Color.B = 1.0 on the touchdown impact flare quad, 0.0 on bolt ribbons
	 *   Color.A = soft endpoint/cloud-entry fade [0..1]
	 */
	void BuildBoltGeometry(const FVector& CloudAnchor, const FVector& EndAnchor,
		const FVector& CameraLocation, EAcLightningStrikeKind Kind, uint32 Seed,
		FAcLightningBoltGeometry& OutGeometry);
}
