#include "AcRadarAcui.h"

#include "AcCompassLand.h"
#include "AcDungeonMap.h"
#include "AcDungeonMapInk.h"
#include "AcRadar.h"
#include "AcRadarSurface.h"
#include "AcUiPresentation.h"
#include "AcUiTheme.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "MattekarMapSubsystem.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

// #8743: the ACUI Compass's land map (compass.md "Map"): the world map's own tiles under the disc (the ACMP pack the
// player's DATs generate, nothing committed), the terrain layers from the streamer's terrain over them, and the view
// cone. Everything turns with the disc and is clipped to it.

static FColor LandToken(const TCHAR* Token, float Opacity)
{
	FLinearColor Color = AcUiTheme::Get().Get(Token, AcUiPresentation::IsHighContrast());
	Color.A *= Opacity;
	return Color.ToFColor(true);
}

/** The disc's turn and scale: absolute AC meters to the surface's local units, and back. */
struct FAcLandFrame
{
	FVector2D Player{FVector2D::ZeroVector};
	FVector2f Center{FVector2f::ZeroVector};
	float Scale = 1.0f;
	float Sin = 0.0f;
	float Cos = 1.0f;

	FVector2f ToScreen(double WorldX, double WorldY) const
	{
		const float East = static_cast<float>(WorldX - Player.X);
		const float North = static_cast<float>(WorldY - Player.Y);
		// AcDungeonMap::ToRadar's turn: the bearing HeadingDegrees is up.
		return Center + FVector2f(East * Cos - North * Sin, -(East * Sin + North * Cos)) * Scale;
	}

	FVector2D ToWorld(const FVector2f& Point) const
	{
		const float Right = (Point.X - Center.X) / Scale;
		const float Forward = -(Point.Y - Center.Y) / Scale;
		return Player + FVector2D(Right * Cos + Forward * Sin, Forward * Cos - Right * Sin);
	}
};

/** The convex polygon Points clipped to the disc: as it is when wholly inside, nothing when wholly outside. */
static bool ClipToDisc(TArrayView<const FVector2f> Points, const FVector2f& Center, float Radius, TArray<FVector2f>& Out)
{
	FBox2f Bounds(ForceInit);
	for (const FVector2f& Point : Points)
	{
		Bounds += Point;
	}
	const FVector2f Nearest(FMath::Clamp(Center.X, Bounds.Min.X, Bounds.Max.X), FMath::Clamp(Center.Y, Bounds.Min.Y, Bounds.Max.Y));
	if (FVector2f::DistSquared(Nearest, Center) > Radius * Radius)
	{
		return false;
	}
	bool bInside = true;
	for (const FVector2f& Point : Points)
	{
		bInside &= FVector2f::DistSquared(Point, Center) <= Radius * Radius;
	}
	Out = bInside ? TArray<FVector2f>(Points.GetData(), Points.Num()) : AcDungeonMap::ClipConvexToCircle(Points, Center, Radius, 64);
	return Out.Num() >= 3;
}

static void DrawLandTiles(UMattekarMapSubsystem& Map, const FAcLandFrame& Frame, double ReachMeters, float ClipRadius,
	float Opacity, float PixelsPerMeter, FSlateWindowElementList& OutDrawElements, int32 Layer, const FGeometry& Geometry)
{
	using namespace AcCompassLand;
	const int32 Level = TileLevelFor(PixelsPerMeter);
	const double TileMeters = LandblockMeters * static_cast<double>(1 << Level);
	const int32 TileCount = WorldLandblocks >> Level;
	const int32 MinX = FMath::Max(0, FMath::FloorToInt32((Frame.Player.X - ReachMeters) / TileMeters));
	const int32 MaxX = FMath::Min(TileCount - 1, FMath::FloorToInt32((Frame.Player.X + ReachMeters) / TileMeters));
	const int32 MinY = FMath::Max(0, FMath::FloorToInt32((Frame.Player.Y - ReachMeters) / TileMeters));
	const int32 MaxY = FMath::Min(TileCount - 1, FMath::FloorToInt32((Frame.Player.Y + ReachMeters) / TileMeters));
	const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
	const FColor Tint = FLinearColor(1.0f, 1.0f, 1.0f, Opacity).ToFColor(false);
	TArray<FVector2f> Clipped;
	TArray<FSlateVertex> Vertices;
	TArray<SlateIndex> Indices;
	for (int32 TileX = MinX; TileX <= MaxX; ++TileX)
	{
		for (int32 TileY = MinY; TileY <= MaxY; ++TileY)
		{
			// The tile's own art, else a coarser one's part of it while it loads (as the Map does).
			const FMattekarMapTileKey Key{Level, TileX, TileY};
			Map.RequestTile(Key);
			UTexture2D* Texture = Map.FindTile(Key);
			FMattekarMapTileKey Drawn = Key;
			for (int32 Ancestor = Level + 1; !Texture && Ancestor <= 8; ++Ancestor)
			{
				Drawn = FMattekarMapTileKey{Ancestor, TileX >> (Ancestor - Level), TileY >> (Ancestor - Level)};
				Map.RequestTile(Drawn);
				Texture = Map.FindTile(Drawn);
			}
			if (!Texture)
			{
				continue;
			}
			const double West = TileX * TileMeters;
			const double South = TileY * TileMeters;
			const FVector2f Corners[] = { Frame.ToScreen(West, South), Frame.ToScreen(West + TileMeters, South),
				Frame.ToScreen(West + TileMeters, South + TileMeters), Frame.ToScreen(West, South + TileMeters) };
			if (!ClipToDisc(Corners, Frame.Center, ClipRadius, Clipped))
			{
				continue;
			}
			// The art's rows run north to south.
			const double DrawnMeters = LandblockMeters * static_cast<double>(1 << Drawn.Level);
			const double DrawnWest = Drawn.X * DrawnMeters;
			const double DrawnNorth = (Drawn.Y + 1) * DrawnMeters;
			Vertices.Reset();
			Indices.Reset();
			for (const FVector2f& Point : Clipped)
			{
				const FVector2D World = Frame.ToWorld(Point);
				const FVector2f Uv(static_cast<float>((World.X - DrawnWest) / DrawnMeters),
					static_cast<float>((DrawnNorth - World.Y) / DrawnMeters));
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point, Uv, Tint));
			}
			for (int32 Index = 1; Index + 1 < Clipped.Num(); ++Index)
			{
				Indices.Append({ 0, static_cast<SlateIndex>(Index), static_cast<SlateIndex>(Index + 1) });
			}
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::Image;
			Brush.SetResourceObject(Texture);
			Brush.ImageSize = FVector2D(TileTexels, TileTexels);
			const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(Brush);
			FSlateDrawElement::MakeCustomVerts(OutDrawElements, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
		}
	}
}

static void DrawTerrainLayers(const AcCompassLand::FLandView& Land, const FAcLandFrame& Frame, double ReachMeters,
	float ClipRadius, float Opacity, FSlateWindowElementList& OutDrawElements, int32 Layer, const FGeometry& Geometry)
{
	using namespace AcCompassLand;
	const FColor Impassable = LandToken(TEXT("radar.impassable"), Opacity);
	const FColor Contour = LandToken(TEXT("radar.contour"), Opacity);
	const FColor IndexContour = LandToken(TEXT("radar.contourIndex"), Opacity);
	const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
	FAcDungeonMapInk Fills;
	FAcDungeonMapInk Lines;
	TArray<FVector2f> Clipped;
	const int32 MinX = FMath::Max(0, FMath::FloorToInt32((Frame.Player.X - ReachMeters) / LandblockMeters));
	const int32 MaxX = FMath::Min(WorldLandblocks - 1, FMath::FloorToInt32((Frame.Player.X + ReachMeters) / LandblockMeters));
	const int32 MinY = FMath::Max(0, FMath::FloorToInt32((Frame.Player.Y - ReachMeters) / LandblockMeters));
	const int32 MaxY = FMath::Min(WorldLandblocks - 1, FMath::FloorToInt32((Frame.Player.Y + ReachMeters) / LandblockMeters));
	for (int32 BlockX = MinX; BlockX <= MaxX; ++BlockX)
	{
		for (int32 BlockY = MinY; BlockY <= MaxY; ++BlockY)
		{
			const FBlock* Block = Land.Terrain->FindBlock((static_cast<uint32>(BlockX) << 8) | static_cast<uint32>(BlockY));
			if (!Block)
			{
				continue;
			}
			const double West = BlockX * LandblockMeters;
			const double South = BlockY * LandblockMeters;
			if (Land.bImpassable && Block->bWholeWater)
			{
				const FVector2f Corners[] = { Frame.ToScreen(West, South), Frame.ToScreen(West + LandblockMeters, South),
					Frame.ToScreen(West + LandblockMeters, South + LandblockMeters), Frame.ToScreen(West, South + LandblockMeters) };
				if (ClipToDisc(Corners, Frame.Center, ClipRadius, Clipped))
				{
					Fills.AddConvex(Transform, Clipped, Impassable);
				}
			}
			else if (Land.bImpassable)
			{
				for (int32 Corner = 0; Corner + 2 < Block->SteepTriangles.Num(); Corner += 3)
				{
					FVector2f Triangle[3];
					for (int32 Offset = 0; Offset < 3; ++Offset)
					{
						const FVector2f& Local = Block->SteepTriangles[Corner + Offset];
						Triangle[Offset] = Frame.ToScreen(West + Local.X, South + Local.Y);
					}
					if (ClipToDisc(Triangle, Frame.Center, ClipRadius, Clipped))
					{
						Fills.AddConvex(Transform, Clipped, Impassable);
					}
				}
			}
			if (!Land.bContours)
			{
				continue;
			}
			for (const FContourSegment& Segment : Block->Contours)
			{
				FVector2f A = Frame.ToScreen(West + Segment.A.X, South + Segment.A.Y);
				FVector2f B = Frame.ToScreen(West + Segment.B.X, South + Segment.B.Y);
				if (AcDungeonMap::ClipSegmentToCircle(A, B, Frame.Center, ClipRadius))
				{
					Lines.AddStroke(Transform, A, B, 1.0f, Segment.bIndex ? IndexContour : Contour);
				}
			}
		}
	}
	const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
		*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	Fills.Draw(OutDrawElements, Layer, Handle);
	Lines.Draw(OutDrawElements, Layer + 1, Handle);
}

int32 AcRadarAcui::DrawLand(const AcCompassLand::FLandView& Land, UMattekarMapSubsystem* Map, float HeadingDegrees,
	float RangeMeters, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
	const FVector2f& Center, float ContactRadius, float DiscRadius, float Opacity)
{
	if (!Land.bShow || !FSlateApplication::IsInitialized() || ContactRadius <= 0.0f || DiscRadius <= 0.0f)
	{
		return LayerId;
	}
	FAcLandFrame Frame;
	Frame.Player = Land.WorldMeters;
	Frame.Center = Center;
	// The blips' scale: a contact Range meters away sits on the contact radius, so the land lies under them.
	Frame.Scale = ContactRadius / FMath::Max(RangeMeters, 1.0f);
	FMath::SinCos(&Frame.Sin, &Frame.Cos, FMath::DegreesToRadians(HeadingDegrees));
	const float ClipRadius = DiscRadius - 0.5f;
	const double ReachMeters = ClipRadius / Frame.Scale;
	if (Map)
	{
		DrawLandTiles(*Map, Frame, ReachMeters, ClipRadius, Opacity, Frame.Scale * Geometry.Scale, OutDrawElements,
			LayerId, Geometry);
	}
	if (Land.Terrain && (Land.bImpassable || Land.bContours))
	{
		DrawTerrainLayers(Land, Frame, ReachMeters, ClipRadius, Opacity, OutDrawElements, LayerId + 1, Geometry);
	}
	return LayerId + 3;
}

void AcRadarAcui::DrawViewCone(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
	const FVector2f& Center, float DiscRadius, float FacingDegrees, float Opacity)
{
	if (!FSlateApplication::IsInitialized() || DiscRadius <= 0.0f)
	{
		return;
	}
	constexpr int32 Steps = 12;
	const FColor Color = LandToken(TEXT("radar.viewCone"), Opacity);
	const float Reach = DiscRadius * AcCompassLand::ViewConeReach;
	const FSlateRenderTransform& Transform = Geometry.GetAccumulatedRenderTransform();
	TArray<FSlateVertex> Vertices;
	TArray<SlateIndex> Indices;
	Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Center, FVector2f::ZeroVector, Color));
	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		const float Degrees = FacingDegrees - AcCompassLand::ViewConeHalfDegrees +
			2.0f * AcCompassLand::ViewConeHalfDegrees * static_cast<float>(Step) / Steps;
		const FVector2f Edge = Center + TurnOffset(FVector2f(0.0f, -Reach), Degrees);
		Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Edge, FVector2f::ZeroVector, Color));
		if (Step > 0)
		{
			Indices.Append({ 0, static_cast<SlateIndex>(Step), static_cast<SlateIndex>(Step + 1) });
		}
	}
	const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(
		*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, Handle, Vertices, Indices, nullptr, 0, 0);
}

const AcCompassLand::FLandView* UAcRadarSurface::GetCompassLand() const
{
	return RadarWidget != nullptr ? RadarWidget->GetCompassLand() : nullptr;
}

UMattekarMapSubsystem* UAcRadarSurface::GetMapSubsystem() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UMattekarMapSubsystem>() : nullptr;
}
