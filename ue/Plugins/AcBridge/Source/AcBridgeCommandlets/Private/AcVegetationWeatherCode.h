#pragma once

// Accepted vegetation surface shaders, shared by fresh generation and live updates.
//
// No absolute world position reaches this node (#3975): at AC's ~49 km a float resolves only to
// about half a centimetre. The coverage lookup gets CoverageUv, computed at large-world precision
// (AcPrecisionField::AddWorldAnchoredUv); the beads, glints and ripples run on FieldCm, the object
// frame (AddObjectFrameCm), and hash with AcPrecisionField.ush.
namespace AcVegetationWeatherCode
{
	inline const TCHAR* GrassHead = TEXT(R"ACVEG(float Leaf = 1.0;

// Same ACCV v3 two-roof exposure rule used by the shared surface graph.
float4 Layers = Texture2DSample(CoverageTexture, CoverageTextureSampler, CoverageUv);
// The UE origin rebases in X and Y only, so origin-relative height is absolute height.
float SurfaceM = Position.z * 0.01;
float Lower = smoothstep(0.35, 0.65, Layers.r) * step(SurfaceM + 0.05, CoverageRoofBaseM + Layers.g * CoverageRoofRangeM);
float Upper = smoothstep(0.35, 0.65, Layers.b) * step(SurfaceM + 0.05, CoverageRoofBaseM + Layers.a * CoverageRoofRangeM);
float SkyOpen = lerp(1.0, 1.0 - saturate(max(Lower, Upper)), saturate(CoverageHasHeight));
float Hydration = saturate(Wetness) * saturate(SurfaceResponseStrength) * SkyOpen;
float Upward = smoothstep(0.15, 0.8, abs(normalize(Normal).z));
float Film = saturate(Hydration * 1.25) * lerp(0.825, 1.0, Upward);
)ACVEG");
	// Stones and bark (ComposeDressingWeather) keep the accepted glossy wet lobe.
	inline const TCHAR* GrassWetDressing = TEXT(R"ACVEG(WetRoughness = lerp(DryRoughness, lerp(0.12, 0.13, Leaf), Film);
WetSpecular = lerp(DrySpecular, 0.75, Film);
)ACVEG");
	// #3816: grass foliage stays just rough enough that Lumen never traces it (0.4 is the Epic
	// foliage cutoff). At 0.13 every wet blade traced its own reflection: about 1.8 ms in rain.
	// MATTEKAR-T: a sheen on every blade (specular 0.5) greyed wet grass against an overcast, dusk
	// or night sky, because a dark blade is dimmer than the sky it reflects. Grass takes the tree
	// leaves' rule: sky-facing blades keep their dry finish and only side-facing blades take a
	// water-film sheen, which reflects the darker surroundings. As with leaves, a blade glossier
	// than the floor stops tracing as soon as it is wet at all, wet-up and dry-down included.
	inline const TCHAR* GrassWetFoliage = TEXT(R"ACVEG(float SideSheen = Film * (1.0 - Upward);
WetRoughness = lerp(Film > 0.0 ? max(DryRoughness, 0.45) : DryRoughness, 0.45, SideSheen);
WetSpecular = lerp(DrySpecular, 0.35, SideSheen);
)ACVEG");
	inline const TCHAR* GrassTail = TEXT(R"ACVEG(
// Sparse, individually offset beads instead of continuous crossed wave bands.
// Retain the previous primary downward travel speed: 11.2 / 0.175 = 64 cm/s.
float3 P = float3(FieldCm.xy / 24.0, (FieldCm.z + Time * 64.0) / 90.0);
float3 Cell = floor(P);
float Seed = AcHash13(Cell);
float3 Random = AcHash33(Cell + 19.19);
float3 Center = 0.25 + Random * 0.5;
float3 D = (frac(P) - Center) / float3(0.16, 0.16, 0.12);
float Bead = pow(saturate(1.0 - dot(D,D)), 2.0) * step(0.45, Seed);
// Each bead is contained within its cell, so cell boundaries remain flat.
float Footprint = max(length(ddx(P) / float3(0.16,0.16,0.12)), length(ddy(P) / float3(0.16,0.16,0.12)));
float Filter = 1.0 - smoothstep(0.5, 2.0, Footprint);
float Height = Bead * 0.675;
float3 N = normalize(Normal);
float3 Dx = ddx(Position), Dy = ddy(Position);
float3 Sx = cross(Dy, N), Sy = cross(N, Dx);
float Det = dot(Dx, Sx);
float3 Gradient = (Sx * ddx(Height) + Sy * ddy(Height)) * sign(Det) / max(abs(Det), 0.0001);
FilmNormalDelta = -Gradient * Film * Filter;
)ACVEG");
	inline const TCHAR* GrassDressingColor = TEXT(R"ACVEG(return DryColor * lerp(1.0, lerp(0.68, 0.84, Leaf), Hydration);
)ACVEG");
	// Wet grass reads darker and slightly more saturated, as wet leaves do (Tree).
	inline const TCHAR* GrassFoliageColor = TEXT(R"ACVEG(float3 GrassWet = DryColor * lerp(1.0, 0.68, Hydration);
return lerp(dot(GrassWet, float3(0.3, 0.59, 0.11)).xxx, GrassWet, 1.0 + 0.3 * Hydration);
)ACVEG");
	// A tree tells leaf from bark by its vertex colour: leaf texels are greener than red.
	inline const TCHAR* TreeLeafFromColor = TEXT(R"ACVEG(float Leaf = step(Color.r + 0.001, Color.g);
)ACVEG");
	// A bark-less plant (fern, rosette, flower, a canopy-only master) whose vertex colour is a pigment
	// or white, not a leaf mask: read as bark, its fronds took the glossy bark film and went grey under
	// a dusk or night sky.
	inline const TCHAR* TreeAllLeaf = TEXT(R"ACVEG(float Leaf = 1.0; // AllLeaf: no bark in this master.
)ACVEG");
	inline const TCHAR* Tree = TEXT(R"ACVEG(
// Same ACCV v3 two-roof exposure rule used by the shared surface graph.
float4 Layers = Texture2DSample(CoverageTexture, CoverageTextureSampler, CoverageUv);
// The UE origin rebases in X and Y only, so origin-relative height is absolute height.
float SurfaceM = Position.z * 0.01;
float Lower = smoothstep(0.35, 0.65, Layers.r) * step(SurfaceM + 0.05, CoverageRoofBaseM + Layers.g * CoverageRoofRangeM);
float Upper = smoothstep(0.35, 0.65, Layers.b) * step(SurfaceM + 0.05, CoverageRoofBaseM + Layers.a * CoverageRoofRangeM);
float SkyOpen = lerp(1.0, 1.0 - saturate(max(Lower, Upper)), saturate(CoverageHasHeight));
float Hydration = saturate(Wetness) * saturate(SurfaceResponseStrength) * SkyOpen;
float Upward = smoothstep(0.15, 0.8, abs(normalize(Normal).z));
float Film = saturate(Hydration * 1.5);

// Broad connected paths around the trunk, anchored to its bark coordinates.
float Angle = atan2(LocalPosition.y, LocalPosition.x);
float Z = LocalPosition.z;
float Bend = 0.65 * sin(Z * 0.018 + sin(Angle) * 2.0);
float MainPath = sin(Angle * 9.0 + Bend);
float JoiningPath = sin(Angle * 17.0 - 0.45 * sin(Z * 0.027 + cos(Angle)));
float Channel = smoothstep(0.35, 0.82, max(MainPath, JoiningPath * 0.85));
float Surge = 0.5 + 0.5 * sin(Z * 0.12 + Time * 2.5 + sin(Angle * 9.0));

// Recognizable heads and trailing rivulets descend along the main channels.
// 63 authored cm/s, with a 160 cm repeat and offset timing around the trunk.
float FallPhase = frac((Z + Time * 63.0) / 160.0 + 0.22 * sin(Angle * 3.0));
float FallOffset = (FallPhase - 0.25) / 0.055;
float Head = exp(-FallOffset * FallOffset);
float Tail = smoothstep(0.25, 0.28, FallPhase) * (1.0 - smoothstep(0.29, 0.52, FallPhase));
float Lane = smoothstep(0.70, 0.96, MainPath) * Channel;
float Bead = Lane * saturate(Head + 0.38 * Tail);
float BarkWet = saturate(Hydration * 1.5) * (1.0 - Leaf);

// #3816: the old leaf film (roughness 0.04, specular 1) traced a reflection per leaf in Lumen and
// washed canopies white. Even a water film's reflectance (specular 0.25) greys leaves that face the
// overcast sky, because a dark leaf is dimmer than the sky it reflects. So the sheen sits on the
// side-facing leaves, which reflect the darker surroundings; sky-facing leaves keep their dry finish
// and only darken (below). Roughness 0.42 keeps Lumen from tracing either (Epic's foliage cutoff is
// 0.4). Sparse droplet glints add sparkle.
float3 GlintP = FieldCm / 7.0;
float3 GlintCell = floor(GlintP);
float GlintSeed = AcHash13(GlintCell);
float3 GlintCenter = 0.3 + 0.4 * AcHash33(GlintCell + 19.19);
float3 GlintD = (frac(GlintP) - GlintCenter) / 0.3;
float Glint = saturate(1.0 - dot(GlintD, GlintD)) * step(0.55, GlintSeed) * Leaf * Film;
// #4568: the sheen is leaf-sized, so it fades once a leaf is a few pixels: a distance crown's cards
// are each many leaves wide and lit whole squares grey. SheenViewCm is the view's width at this depth
// (pixel footprint x view pixels), independent of resolution like the LOD screen size; the earliest
// card switch, the wind broadleaf's, is at about 156 m, so the sheen is gone by 110 m.
float SheenViewCm = max(length(ddx(Position)), length(ddy(Position))) * View.ViewSizeAndInvSize.x;
float SideSheen = Film * (1.0 - Upward) * (1.0 - smoothstep(6000.0, 11000.0, SheenViewCm));
// A master whose dry leaf is glossier than the floor stops tracing as soon as it is wet at all,
// wet-up and dry-down included.
float WetLeafRoughness = Film > 0.0 ? max(DryRoughness, 0.42) : DryRoughness;
float LeafRoughness = lerp(lerp(WetLeafRoughness, 0.42, SideSheen), 0.42, Glint);
float LeafSpecular = lerp(lerp(DrySpecular, 0.25, SideSheen), 0.6, Glint);
WetRoughness = lerp(lerp(DryRoughness, 0.12, Film), LeafRoughness, Leaf);
WetSpecular = lerp(lerp(DrySpecular, 1.0, Film), LeafSpecular, Leaf);

WetRoughness = lerp(WetRoughness, lerp(0.62, 0.08, Channel), BarkWet);
WetSpecular = lerp(WetSpecular, lerp(0.28, 0.85, Channel), BarkWet);

WetRoughness = lerp(WetRoughness, 0.025, Bead * BarkWet * 0.25);
WetSpecular = lerp(WetSpecular, 1.0, Bead * BarkWet * 0.25);
// Bark relief keeps its accepted filter scale.
float3 BarkP = FieldCm * float3(0.125, 0.125, 0.055);
float BarkFilter = 1.0 - smoothstep(0.5, 2.0, max(length(ddx(BarkP)), length(ddy(BarkP))));

// Leaf and cap water: drops falling straight down through world space. Each drop is a round head
// with a thinner trail above it, held inside one 3D cell, and the whole field translates in -Z.
// A drop crossing any surface therefore runs down its slope and off its edge, stretched into a
// streak on steep faces and a brief round drop on flat tops. A tilted travelling plane wave used
// to sit here: its fronts moved sideways, which read as rows sliding around a large cap.
float3 N = normalize(Normal);
float3 DropP = float3(FieldCm.xy / 32.0, (FieldCm.z + Time * 90.0) / 120.0);
float3 DropCell = floor(DropP);
float3 DropJitter = AcHash33(DropCell + 7.3);
float3 DropLocal = frac(DropP) - float3(0.3 + 0.4 * DropJitter.xy, 0.5);
float DropAcross = length(DropLocal.xy) / lerp(0.10, 0.16, DropJitter.z);
// Squared by multiplication: HLSL pow is undefined for the negative rise below the head.
float DropRise = (DropLocal.z + 0.2) / 0.12;
float DropHeadShape = saturate(1.0 - DropAcross * DropAcross - DropRise * DropRise);
float DropHead = DropHeadShape * DropHeadShape;
float DropTrailWidth = lerp(1.0, 0.4, saturate((DropLocal.z + 0.2) / 0.6));
float DropTrail = saturate(1.0 - DropAcross / DropTrailWidth)
	* smoothstep(-0.2, -0.1, DropLocal.z) * (1.0 - smoothstep(0.25, 0.45, DropLocal.z));
// Water on a flat top sits as film rather than blinking drops.
float DropSlope = lerp(0.25, 1.0, 1.0 - smoothstep(0.80, 0.97, abs(N.z)));
float DropActive = step(0.5, AcHash13(DropCell + 41.7)) * DropSlope;
float LeafHeight = (DropHead + 0.8 * DropTrail) * DropActive * 1.2;
float DropFootprint = max(length(ddx(DropP) / float3(0.13, 0.13, 0.12)),
	length(ddy(DropP) / float3(0.13, 0.13, 0.12)));
float DropFilter = 1.0 - smoothstep(0.5, 2.0, DropFootprint);
float Filter = lerp(BarkFilter, DropFilter, Leaf);
// The drop reads as a darker wet trail behind a bright head. Both fade with the relief filter, so a
// distant canopy keeps its accepted look, and the head stays at the leaf roughness floor (0.42) so
// Lumen still does not trace leaves (#3816).
float DropMask = Leaf * Film * DropFilter * DropActive;
WetRoughness = lerp(WetRoughness, 0.42, saturate(DropHead) * DropMask);
WetSpecular = lerp(WetSpecular, 0.6, saturate(DropHead) * DropMask);

// Raised film and slow pulses remain inside the connected channels.
float BarkHeight = Channel * (0.28 + 0.55 * Surge) + Lane * (0.5 * Head + 0.0875 * Tail);
float Height = lerp(BarkHeight, LeafHeight, Leaf);
float3 Dx = ddx(Position), Dy = ddy(Position);
float3 Sx = cross(Dy, N), Sy = cross(N, Dx);
float Det = dot(Dx, Sx);
float3 Gradient = (Sx * ddx(Height) + Sy * ddy(Height)) * sign(Det) / max(abs(Det), 0.0001);
FilmNormalDelta = -Gradient * Film * Filter;

// Wet foliage reads darker and slightly more saturated.
float3 LeafWet = DryColor * lerp(1.0, 0.68, Hydration);
float3 LeafColor = lerp(dot(LeafWet, float3(0.3, 0.59, 0.11)).xxx, LeafWet, 1.0 + 0.3 * Hydration);
LeafColor *= 1.0 - 0.45 * saturate(DropHead + 0.8 * DropTrail) * DropMask;
// Absorption gives the face-on view a readable channel pattern without emission.
float BarkAbsorption = lerp(0.92, 0.42 + 0.10 * Surge, Channel);
float3 BarkColor = DryColor * lerp(1.0, BarkAbsorption, saturate(Hydration * 1.5));

// Accepted subtle bead contrast preserves face-on readability.
// Lit base color, not emission; the original bark remains beneath the film.
BarkColor = lerp(BarkColor, BarkColor * 1.3 + float3(0.16, 0.18, 0.19), Bead * BarkWet * 0.2125);
return lerp(BarkColor, LeafColor, Leaf);
)ACVEG");
}
