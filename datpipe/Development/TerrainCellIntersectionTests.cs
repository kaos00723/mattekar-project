using System.Numerics;
using Clipper2Lib;

using DatPipe.Dat;

namespace DatPipe;

internal static class TerrainCellIntersectionTests
{
    private static bool PortalWinding()
    {
        var shape = new CellStructBuilder();
        shape.Add(new[] { Vector3.Zero, Vector3.UnitX, Vector3.UnitY }, Vector3.UnitZ, portal: true);
        var environment = new DatEnvironment(0x0D000001, new Dictionary<uint, DatCellStruct> { [0] = shape.Build() });
        var cache = new Dictionary<uint, DatEnvironment?> { [1] = environment };
        // Decode both sides through the DAT reader, as with the real adjacent monument cells.
        var forward = Portal(0, portalSide: false, otherCell: 0);
        var reverse = Portal(0, portalSide: true, otherCell: 0);
        var a = EnvCells.ShapeVolumeTris(1, 0, cache, new[] { forward }, Quaternion.Identity);
        var b = EnvCells.ShapeVolumeTris(1, 0, cache, new[] { reverse }, Quaternion.Identity);
        return Vector3.Cross(a[1] - a[0], a[2] - a[0]).Z == 1 &&
            Vector3.Cross(b[1] - b[0], b[2] - b[0]).Z == -1;
    }

    // A portal decoded through the retail CCellPortal layout: flags, polygon, other cell, other
    // portal (u16 each).
    private static DatCellPortal Portal(ushort polygonId, bool portalSide, ushort otherCell)
    {
        using var data = new MemoryStream();
        using var writer = new BinaryWriter(data);
        writer.Write((ushort)(portalSide ? 0 : 2));
        writer.Write(polygonId);
        writer.Write(otherCell);
        writer.Write((ushort)0);
        var cursor = new DatCursor(data.ToArray());
        return DatCellPortal.Unpack(ref cursor);
    }

    // A 10 x 4 x 3 m passage cell like the arches under the B370 fort walkway (#3780): drawn
    // ceiling and end walls, outside portals at both sides, and an outside portal as its floor.
    // Portal windings face out of the cell; PortalSide turns them inward, as in the DAT.
    // openTop moves the floor portal to the ceiling instead: the opening above a descent.
    // floorTo leads the floor portal into another cell, like a storey opening (3A11).
    private static (Dictionary<uint, DatEnvironment?> Cache, DatCellPortal[] Portals)
        Passage(bool openTop = false, ushort floorTo = 0xFFFF)
    {
        var shape = new CellStructBuilder();
        Vector3 P(float x, float y, float z) => new(x, y, z);
        var floor = new[] { P(0, -2, 0), P(10, -2, 0), P(10, 2, 0), P(0, 2, 0) };
        var ceiling = new[] { P(0, -2, 3), P(10, -2, 3), P(10, 2, 3), P(0, 2, 3) };
        shape.Add(openTop ? ceiling : floor, openTop ? Vector3.UnitZ : -Vector3.UnitZ, portal: true);
        shape.Add(openTop ? floor : ceiling, openTop ? Vector3.UnitZ : -Vector3.UnitZ);
        shape.Add(new[] { P(0, -2, 0), P(10, -2, 0), P(10, -2, 3), P(0, -2, 3) }, -Vector3.UnitY, portal: true);
        shape.Add(new[] { P(0, 2, 0), P(10, 2, 0), P(10, 2, 3), P(0, 2, 3) }, Vector3.UnitY, portal: true);
        shape.Add(new[] { P(0, -2, 0), P(0, 2, 0), P(0, 2, 3), P(0, -2, 3) }, Vector3.UnitX);
        shape.Add(new[] { P(10, -2, 0), P(10, 2, 0), P(10, 2, 3), P(10, -2, 3) }, -Vector3.UnitX);
        var environment = new DatEnvironment(0x0D000001, new Dictionary<uint, DatCellStruct> { [0] = shape.Build() });
        var portals = new[] { (ushort)0, (ushort)2, (ushort)3 }
            .Select(id => Portal(id, portalSide: true, otherCell: id == 0 ? floorTo : (ushort)0xFFFF)).ToArray();
        return (new() { [1] = environment }, portals);
    }

    // Closed wedge: a four-metre descent, with a roof that dips below ground halfway
    // down. Side faces include what would be invisible cell portals in the DAT.
    private static Vector3[] Wedge(float roofStart, float roofEnd)
    {
        var triangles = new List<Vector3>();
        var a = new Vector3(10, 10, 0); var b = new Vector3(14, 10, 0);
        var c = new Vector3(14, 18, -4); var d = new Vector3(10, 18, -4);
        var e = new Vector3(10, 10, roofStart); var f = new Vector3(14, 10, roofStart);
        var g = new Vector3(14, 18, roofEnd); var h = new Vector3(10, 18, roofEnd);
        void Quad(Vector3 p, Vector3 q, Vector3 r, Vector3 s)
            => triangles.AddRange(new[] { p, q, r, p, r, s });
        Quad(a, b, c, d); Quad(h, g, f, e);
        Quad(b, a, e, f); Quad(c, b, f, g);
        Quad(d, c, g, h); Quad(a, d, h, e);
        return triangles.ToArray();
    }

    // Closed 4 x 8 m room over the same footprint as the wedge, floor at z0 and ceiling at z1.
    private static Vector3[] Box(float z0, float z1)
        => Wedge(z1, z1).Select(v => v.Z < z1 - 1e-3f ? new Vector3(v.X, v.Y, z0) : v).ToArray();

    internal static int Run()
    {
        int failures = 0;
        void Area(string name, Vector3[] triangles, double expected,
            Func<float, float, float>? height = null, int lbX = 169, int lbY = 180, bool closed = false)
        {
            var paths = TerrainCellIntersection.Build(triangles, lbX, lbY, height ?? ((_, _) => 0), closed);
            double actual = Clipper.Area(paths);
            if (Math.Abs(actual - expected) <= 0.005) return;
            Console.Error.WriteLine($"FAIL {name}: area {actual:F6}, expected {expected:F6}");
            failures++;
        }
        Area("descending entrance", Wedge(2, -2), 16);
        Area("buried basement", Wedge(2, 2).Select(v => v - new Vector3(0, 0, 8)).ToArray(), 0);
        Area("room above terrain", Wedge(6, 6).Select(v => v + new Vector3(0, 0, 5)).ToArray(), 0);
        Area("coplanar floor", Wedge(2, 2).Select(v => new Vector3(v.X, v.Y, Math.Max(v.Z, 0))).ToArray(), 32);
        // A closed room under a hillside whose ceiling grazes it (#8184): roof flat at z = 5.5 over
        // a floor descending from 0 to -4. Terrain at 4 stands over 3 m above the floor everywhere
        // and 1.5 m under the roof, so it stays and hides the room as in retail. Under a 4.5 m roof
        // at terrain 2.75 the floor lies within 3 m of it for y < 10.5, and that strip is still cut. A stairwell rising a
        // full storey past the ground (roof 3.5 m over terrain 2) and a cell open to the landscape
        // keep the whole cut.
        Area("closed room under a grazing roof keeps the terrain", Wedge(5.5f, 5.5f), 0, (_, _) => 4, closed: true);
        Area("closed room still cuts near its floor", Wedge(4.5f, 4.5f), 2, (_, _) => 2.75f, closed: true);
        Area("stairwell rising past the ground cuts", Wedge(5.5f, 5.5f), 32, (_, _) => 2, closed: true);
        Area("open cell under a grazing roof cuts", Wedge(5.5f, 5.5f), 32, (_, _) => 4);
        // Two storeys in one closed cell, floors at 0 and 6 under a roof at 9, terrain at 8: the
        // upper room's floor is 2 m under the ground, so the lower floor must not pair with the
        // roof to keep the terrain.
        Area("upper storey near the ground cuts", Box(0, 4).Concat(Box(6, 9)).ToArray(), 32, (_, _) => 8, closed: true);
        Area("upper storey deep under a grazing roof keeps", Box(0, 2).Concat(Box(4, 9.5f)).ToArray(), 0, (_, _) => 8, closed: true);
        // The thresholds include their ends: a floor exactly 3 m under and a ceiling exactly 2 m
        // over the terrain keep it; a hair less floor depth or more ceiling height cuts.
        Area("floor 3 m under and ceiling 2 m over keeps", Box(5, 10), 0, (_, _) => 8, closed: true);
        Area("floor under 3 m cuts", Box(5.01f, 10), 32, (_, _) => 8, closed: true);
        Area("ceiling over 2 m cuts", Box(5, 10.01f), 32, (_, _) => 8, closed: true);
        var rotation = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, 0.37f);
        var moved = Wedge(2, -2).Select(v => Vector3.Transform(v, rotation) + new Vector3(30, 20, 7)).ToArray();
        Area("rotated placement across terrain splits", moved, 16, (_, _) => 7);
        // The terrain plane crosses the descending roof at y=12 instead of y=14.
        Area("sloping terrain", Wedge(2, -2), 8, (_, y) => 0.5f * (y - 10));
        Area("other terrain diagonal", Wedge(2, -2), 8, (_, y) => 0.5f * (y - 10), 0, 0);
        Area("outside block", Wedge(2, -2).Select(v => v + new Vector3(200, 0, 0)).ToArray(), 0);
        Area("empty geometry", Array.Empty<Vector3>(), 0);
        if (!PortalWinding())
        {
            Console.Error.WriteLine("FAIL adjacent cells must orient their shared portal oppositely");
            failures++;
        }
        var offset = new Vector3(20, 20, 0);
        var (passage, passagePortals) = Passage();
        // Terrain 0.2 m above the passage's floor portal: the landscape is the ground there.
        Area("open passage floor keeps terrain", EnvCells.ShapeVolumeTris(1, 0, passage, passagePortals, Quaternion.Identity)
            .Select(v => v + offset).ToArray(), 0, (_, _) => 0.2f);
        var (descent, descentPortals) = Passage(openTop: true);
        Area("outside opening above a descent still cuts", EnvCells.ShapeVolumeTris(1, 0, descent, descentPortals, Quaternion.Identity)
            .Select(v => v + offset).ToArray(), 40, (_, _) => 2f);
        // Turned upside down, the floor portal faces world down: a closed lid over a room buried
        // under the terrain, which cancels out instead of cutting.
        var flip = Quaternion.CreateFromAxisAngle(Vector3.UnitX, MathF.PI);
        Area("upside-down passage classifies its portal in world space", EnvCells.ShapeVolumeTris(1, 0, passage,
                passagePortals, flip).Select(v => Vector3.Transform(v, flip) + offset).ToArray(), 0, (_, _) => 1f);
        // Coplanar floors and roofs exclude portals onto the landscape, but keep a portal into
        // another cell of the building: its space continues through it.
        void Surfaces(string name, ushort floorTo, int expectedTris, int expectedFloor)
        {
            var (cache, portals) = Passage(floorTo: floorTo);
            var surface = EnvCells.ShapeSurfaceTris(1, 0, cache, portals);
            int floor = 0;
            for (int t = 0; t + 2 < surface.Length; t += 3)
                if (Math.Abs(Vector3.Normalize(Vector3.Cross(surface[t + 1] - surface[t],
                        surface[t + 2] - surface[t])).Z) > 0.5f && surface[t].Z == 0)
                    floor++;
            if (surface.Length == 3 * expectedTris && floor == expectedFloor) return;
            Console.Error.WriteLine($"FAIL {name}: {surface.Length / 3} triangles, {floor} at floor level; " +
                                    $"expected {expectedTris} and {expectedFloor}");
            failures++;
        }
        Surfaces("outside floor portal is not a surface", 0xFFFF, 6, 0);
        Surfaces("storey opening is a surface", 0x0101, 8, 2);
        Console.WriteLine($"terrain-cut-self-test: {(failures == 0 ? "PASS" : "FAIL")} ({failures} failures)");
        return failures == 0 ? 0 : 1;
    }
}
