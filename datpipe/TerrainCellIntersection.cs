using System.Numerics;
using Clipper2Lib;

namespace DatPipe;

/// <summary>Intersect the terrain with a closed interior cell, including its portal faces.
/// AC cell polygons face inward: projected faces below the terrain add at floors and subtract
/// at ceilings. Positive winding therefore selects exactly the terrain inside the cell volume.
/// A buried room cancels out; a descending entrance does not. Work per terrain split so sloping
/// ground uses the same planes as the runtime, rather than a centroid or bilinear approximation.
/// A closed cell (no portal onto the landscape) whose ceiling only grazes the surface keeps the
/// terrain where no floor lies less than <see cref="KeptAboveFloorM"/> under it and a ceiling lies
/// at most <see cref="KeptBelowCeilingM"/> over it: no one inside sees the ground's top there,
/// and it hides the room from outside, as retail does (Dark Destiny's hilltop rooms at 0xA9B4,
/// #8184). A stairwell rising a full storey past the ground, or a cell open to the landscape,
/// keeps the full cut.</summary>
internal static class TerrainCellIntersection
{
    // Above a standing player's eye and the chase camera in a room; a floor less than this far
    // under the terrain still sees the ground, so the terrain is cut there.
    internal const float KeptAboveFloorM = 3f;
    // A ceiling at most this far over the terrain only grazes the surface.
    internal const float KeptBelowCeilingM = 2f;
    private const float FloorMinNz = 0.5f;   // |normal.z| share for a face to count as floor or ceiling

    internal static PathsD Build(Vector3[] triangles, int lbX, int lbY,
        Func<float, float, float> terrainHeight, bool closedCell = false)
    {
        var result = new PathsD();
        if (triangles.Length == 0) return result;
        float minX = triangles.Min(v => v.X), maxX = triangles.Max(v => v.X);
        float minY = triangles.Min(v => v.Y), maxY = triangles.Max(v => v.Y);
        if (maxX <= 0 || maxY <= 0 || minX >= 192 || minY >= 192) return result;
        int firstX = Math.Clamp((int)MathF.Floor(minX / 24), 0, 7);
        int lastX = Math.Clamp((int)MathF.Floor(maxX / 24), 0, 7);
        int firstY = Math.Clamp((int)MathF.Floor(minY / 24), 0, 7);
        int lastY = Math.Clamp((int)MathF.Floor(maxY / 24), 0, 7);
        var floors = closedCell ? Facing(triangles, up: true) : Array.Empty<Vector3>();
        var ceilings = closedCell ? Facing(triangles, up: false) : Array.Empty<Vector3>();
        for (int x = firstX; x <= lastX; x++)
        for (int y = firstY; y <= lastY; y++)
        {
            Vector3 Corner(int dx, int dy)
            {
                float px = (x + dx) * 24, py = (y + dy) * 24;
                return new Vector3(px, py, terrainHeight(px, py));
            }
            var ll = Corner(0, 0); var lr = Corner(1, 0);
            var tl = Corner(0, 1); var tr = Corner(1, 1);
            if (!LandSplit.CutsSouthWestToNorthEast(lbX, lbY, x, y))
            {
                AddSplit(triangles, floors, ceilings, ll, lr, tl, result);
                AddSplit(triangles, floors, ceilings, lr, tr, tl, result);
            }
            else
            {
                AddSplit(triangles, floors, ceilings, ll, lr, tr, result);
                AddSplit(triangles, floors, ceilings, tl, ll, tr, result);
            }
        }
        return Clipper.Union(result, new PathsD(), FillRule.NonZero, 4);
    }

    /// <summary>The cell's floors (up) or ceilings (down), wound to face up so that where they fall
    /// below the terrain they add positive winding.</summary>
    private static Vector3[] Facing(Vector3[] triangles, bool up)
    {
        var faces = new List<Vector3>();
        for (int i = 0; i + 2 < triangles.Length; i += 3)
        {
            var normal = Vector3.Cross(triangles[i + 1] - triangles[i], triangles[i + 2] - triangles[i]);
            float length = normal.Length();
            if (length < 1e-6f || (up ? normal.Z : -normal.Z) / length < FloorMinNz) continue;
            faces.Add(triangles[i]);
            faces.Add(triangles[up ? i + 1 : i + 2]);
            faces.Add(triangles[up ? i + 2 : i + 1]);
        }
        return faces.ToArray();
    }

    private static void AddSplit(Vector3[] triangles, Vector3[] floors, Vector3[] ceilings,
        Vector3 a, Vector3 b, Vector3 c, PathsD result)
    {
        var normal = Vector3.Cross(b - a, c - a);
        var section = BelowTerrain(triangles, a, normal);
        if (floors.Length > 0 && ceilings.Length > 0)
        {
            // Kept: a ceiling lies at most KeptBelowCeilingM over the terrain and no floor lies
            // less than KeptAboveFloorM under it. Each face is banded on its own, so a floor of one
            // storey and a ceiling of another never qualify together.
            var kept = Clipper.Difference(Band(ceilings, a, normal, KeptBelowCeilingM, 0),
                Band(floors, a, normal, 0, KeptAboveFloorM), FillRule.NonZero, 4);
            section = Clipper.Difference(section, kept, FillRule.NonZero, 4);
        }
        var split = new PathsD { new() { new(a.X, a.Y), new(b.X, b.Y), new(c.X, c.Y) } };
        result.AddRange(Clipper.Intersect(section, split, FillRule.NonZero, 4));
    }

    /// <summary>Where some up-wound face lies at a height z with
    /// terrain - under &lt; z &lt;= terrain + over (BelowTerrain keeps points on the plane): lowered by over it falls under the terrain,
    /// raised by under it does not.</summary>
    private static PathsD Band(Vector3[] faces, Vector3 a, Vector3 normal, float over, float under)
    {
        var band = new PathsD();
        for (int i = 0; i + 2 < faces.Length; i += 3)
        {
            var face = new[] { faces[i], faces[i + 1], faces[i + 2] };
            var lowered = BelowTerrain(face.Select(v => v - new Vector3(0, 0, over)).ToArray(), a, normal);
            if (lowered.Count == 0) continue;
            var raised = BelowTerrain(face.Select(v => v + new Vector3(0, 0, under)).ToArray(), a, normal);
            band.AddRange(Clipper.Difference(lowered, raised, FillRule.NonZero, 4));
        }
        return Clipper.Union(band, new PathsD(), FillRule.NonZero, 4);
    }

    /// <summary>The positive-winding projection of the faces' parts below the terrain plane.</summary>
    private static PathsD BelowTerrain(Vector3[] triangles, Vector3 a, Vector3 normal)
    {
        var below = new PathsD();
        for (int i = 0; i + 2 < triangles.Length; i += 3)
        {
            // Sutherland-Hodgman against the terrain plane. Preserve source winding:
            // normalising every projected triangle would also cut above basement ceilings.
            var polygon = new PathD();
            var previous = triangles[i + 2];
            double previousDistance = Vector3.Dot(previous - a, normal);
            for (int j = 0; j < 3; j++)
            {
                var current = triangles[i + j];
                double distance = Vector3.Dot(current - a, normal);
                if ((distance <= 0) != (previousDistance <= 0))
                {
                    double t = previousDistance / (previousDistance - distance);
                    polygon.Add(new PointD(previous.X + (current.X - previous.X) * t,
                        previous.Y + (current.Y - previous.Y) * t));
                }
                if (distance <= 0) polygon.Add(new PointD(current.X, current.Y));
                previous = current;
                previousDistance = distance;
            }
            if (polygon.Count >= 3) below.Add(polygon);
        }
        return Clipper.Union(below, new PathsD(), FillRule.Positive, 4);
    }
}
