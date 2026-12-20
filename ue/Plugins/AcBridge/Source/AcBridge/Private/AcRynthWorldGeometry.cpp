#include "AcRynthWorldGeometry.h"

#include "Containers/Map.h"
#include "ProceduralMeshComponent.h"
#include "Util/AcFrameMath.h"

namespace RynthShapes = AcCore::RynthLink::Shapes;

namespace AcRynthWorld
{
	static float LandblockEast(uint32 Landblock)
	{
		return static_cast<float>((Landblock >> 24) & 0xFFu) * AcUtil::AcLandblockMeters;
	}

	static float LandblockNorth(uint32 Landblock)
	{
		return static_cast<float>((Landblock >> 16) & 0xFFu) * AcUtil::AcLandblockMeters;
	}

	FVector ToUe(uint32 Landblock, float X, float Y, float Z, const FIntVector& OriginCm)
	{
		// D3D axes to AC's: east stays, north is AC's y, up is AC's z.
		return AcUtil::AcWorldToUe(FVector(LandblockEast(Landblock) + X, LandblockNorth(Landblock) + Z, Y), OriginCm);
	}

	static FColor ToColor(uint32 Argb)
	{
		return FColor(static_cast<uint8>(Argb >> 16), static_cast<uint8>(Argb >> 8), static_cast<uint8>(Argb),
			static_cast<uint8>(Argb >> 24));
	}

	/** Adds a quad (A B C D around its edge) both ways round. */
	static void AddQuad(FMesh& Mesh, const FVector& A, const FVector& B, const FVector& C, const FVector& D)
	{
		const int32 First = Mesh.Vertices.Num();
		Mesh.Vertices.Append({A, B, C, D});
		Mesh.Indices.Append({First, First + 1, First + 2, First, First + 2, First + 3});
		Mesh.Indices.Append({First, First + 2, First + 1, First, First + 3, First + 2});
	}

	static void AddLine(FMesh& Mesh, uint32 Landblock, const float* Values, const FIntVector& OriginCm)
	{
		const float DeltaX = Values[3] - Values[0];
		const float DeltaY = Values[4] - Values[1];
		const float DeltaZ = Values[5] - Values[2];
		const float Length = FMath::Sqrt(DeltaX * DeltaX + DeltaZ * DeltaZ);
		if (Length < 0.001f && FMath::Abs(DeltaY) < 0.001f)
		{
			return;
		}
		// A vertical line has no ground direction: its strip runs east-west.
		const float SideX = Length < 0.001f ? Values[6] : -DeltaZ / Length * Values[6];
		const float SideZ = Length < 0.001f ? 0.0f : DeltaX / Length * Values[6];
		auto At = [&](float X, float Y, float Z) { return ToUe(Landblock, X, Y, Z, OriginCm); };
		AddQuad(Mesh, At(Values[0] - SideX, Values[1], Values[2] - SideZ), At(Values[0] + SideX, Values[1], Values[2] + SideZ),
			At(Values[3] + SideX, Values[4], Values[5] + SideZ), At(Values[3] - SideX, Values[4], Values[5] - SideZ));
		AddQuad(Mesh, At(Values[0], Values[1], Values[2]), At(Values[3], Values[4], Values[5]),
			At(Values[3], Values[4] + LineWallMeters, Values[5]), At(Values[0], Values[1] + LineWallMeters, Values[2]));
	}

	static void AddRing(FMesh& Mesh, uint32 Landblock, const float* Values, const FIntVector& OriginCm)
	{
		const float CenterX = Values[0];
		const float Ground = Values[1];
		const float CenterZ = Values[2];
		const float Radius = Values[3];
		const float Inner = FMath::Max(0.01f, Radius - Values[4]);
		const float Outer = Radius + Values[4];
		const float Top = Ground + FMath::Max(Values[5], 0.1f);
		for (int32 Segment = 0; Segment < RingSegments; ++Segment)
		{
			const float Start = 2.0f * PI * Segment / RingSegments;
			const float End = 2.0f * PI * (Segment + 1) / RingSegments;
			const float StartCos = FMath::Cos(Start);
			const float StartSin = FMath::Sin(Start);
			const float EndCos = FMath::Cos(End);
			const float EndSin = FMath::Sin(End);
			auto At = [&](float Distance, float Cos, float Sin, float Height)
			{
				return ToUe(Landblock, CenterX + Distance * Cos, Height, CenterZ + Distance * Sin, OriginCm);
			};
			AddQuad(Mesh, At(Radius, StartCos, StartSin, Ground), At(Radius, EndCos, EndSin, Ground),
				At(Radius, EndCos, EndSin, Top), At(Radius, StartCos, StartSin, Top));
			AddQuad(Mesh, At(Inner, StartCos, StartSin, Ground), At(Outer, StartCos, StartSin, Ground),
				At(Outer, EndCos, EndSin, Ground), At(Inner, EndCos, EndSin, Ground));
		}
	}

	static void AddTriangle(FMesh& Mesh, uint32 Landblock, const float* Values, const FIntVector& OriginCm)
	{
		const int32 First = Mesh.Vertices.Num();
		Mesh.Vertices.Append({ToUe(Landblock, Values[0], Values[1], Values[2], OriginCm),
			ToUe(Landblock, Values[3], Values[4], Values[5], OriginCm), ToUe(Landblock, Values[6], Values[7], Values[8], OriginCm)});
		Mesh.Indices.Append({First, First + 1, First + 2, First, First + 2, First + 1});
	}

	TArray<FMesh> BuildMeshes(const AcCore::RynthLink::FDraw3D& Shapes, const FIntVector& OriginCm)
	{
		TArray<FMesh> Meshes;
		TMap<uint32, int32> ByColor;
		for (const AcCore::RynthLink::FShape3D& Shape : Shapes.Shapes)
		{
			int32& Index = ByColor.FindOrAdd(Shape.Argb, INDEX_NONE);
			if (Index == INDEX_NONE)
			{
				Index = Meshes.AddDefaulted();
				Meshes[Index].Color = ToColor(Shape.Argb);
			}
			FMesh& Mesh = Meshes[Index];
			switch (Shape.Kind)
			{
			case RynthShapes::Line:
				AddLine(Mesh, Shapes.Landblock, Shape.Values, OriginCm);
				break;
			case RynthShapes::Ring:
				AddRing(Mesh, Shapes.Landblock, Shape.Values, OriginCm);
				break;
			case RynthShapes::Triangle:
				AddTriangle(Mesh, Shapes.Landblock, Shape.Values, OriginCm);
				break;
			default:
				break;
			}
		}
		Meshes.RemoveAll([](const FMesh& Mesh) { return Mesh.Indices.IsEmpty(); });
		return Meshes;
	}

	int32 FillShapeMesh(UProceduralMeshComponent& ShapeMesh, const AcCore::RynthLink::FDraw3D& Shapes, const FIntVector& OriginCm)
	{
		const TArray<FMesh> Meshes = BuildMeshes(Shapes, OriginCm);
		TArray<FVector> Vertices;
		TArray<int32> Indices;
		TArray<FColor> Colors;
		for (const FMesh& Mesh : Meshes)
		{
			const int32 Base = Vertices.Num();
			Vertices.Append(Mesh.Vertices);
			Colors.SetNum(Vertices.Num());
			for (int32 Vertex = Base; Vertex < Vertices.Num(); ++Vertex)
			{
				Colors[Vertex] = Mesh.Color;
			}
			for (const int32 Index : Mesh.Indices)
			{
				Indices.Add(Base + Index);
			}
		}
		ShapeMesh.SetWorldTransform(FTransform::Identity);
		// The vertex colour carries the ARGB's bytes as sent; M_RynthShape draws them as display values.
		ShapeMesh.CreateMeshSection(0, Vertices, Indices, {}, {}, Colors, {}, false);
		return Meshes.Num();
	}

	FAcNativeRynthCamera MakeCamera(const FMatrix& UeViewProjection, const FVector& ViewOriginUe, const FIntVector& OriginCm,
		float Width, float Height)
	{
		// The landblock under the camera (any landblock would do: Rynth shifts points by the landblocks between).
		const double East = (ViewOriginUe.X + OriginCm.X) / AcUtil::AcToUe;
		const double North = -(ViewOriginUe.Y + OriginCm.Y) / AcUtil::AcToUe;
		const int32 LandblockX = FMath::Clamp(FMath::FloorToInt32(East / AcUtil::AcLandblockMeters), 0, AcUtil::AcExteriorLandblockCount - 1);
		const int32 LandblockY = FMath::Clamp(FMath::FloorToInt32(North / AcUtil::AcLandblockMeters), 0, AcUtil::AcExteriorLandblockCount - 1);
		FAcNativeRynthCamera Camera;
		Camera.Landblock = (static_cast<uint32>(LandblockX) << 24) | (static_cast<uint32>(LandblockY) << 16);
		Camera.Width = Width;
		Camera.Height = Height;
		// The landblock's frame to UE (row vectors, as ToUe): X east -> UE x, Y up -> UE z, Z north -> UE -y, in cm.
		const double Scale = AcUtil::AcToUe;
		const FMatrix LandblockToUe(
			FPlane(Scale, 0.0, 0.0, 0.0),
			FPlane(0.0, 0.0, Scale, 0.0),
			FPlane(0.0, -Scale, 0.0, 0.0),
			FPlane(LandblockX * AcUtil::AcLandblockMeters * Scale - OriginCm.X,
				-LandblockY * AcUtil::AcLandblockMeters * Scale - OriginCm.Y, -static_cast<double>(OriginCm.Z), 1.0));
		// UE's reversed Z (near 1, far 0) to the spec's depth: 0 at the near plane, w far away.
		FMatrix ForwardDepth = FMatrix::Identity;
		ForwardDepth.M[2][2] = -1.0;
		ForwardDepth.M[3][2] = 1.0;
		const FMatrix ViewProjection = LandblockToUe * UeViewProjection * ForwardDepth;
		for (int32 Row = 0; Row < 4; ++Row)
		{
			for (int32 Column = 0; Column < 4; ++Column)
			{
				Camera.ViewProjection[Row * 4 + Column] = static_cast<float>(ViewProjection.M[Row][Column]);
			}
		}
		return Camera;
	}
}
