using DatPipe.Dat;

namespace DatPipe;

internal static class RoomsBuildingsShowTests
{
    public static int Run()
    {
        // One building whose first portal opens into 0x0100 and lists 0x0101, and whose second only opens
        // into 0x0105. Nothing lists 0x0102, a room its removed building left behind (#9355).
        var shown = EnvCells.RoomsBuildingsShow(new[] { Building((0x0100, new ushort[] { 0x0101 }), (0x0105, Array.Empty<ushort>())) });
        bool passed = shown.SetEquals(new ushort[] { 0x0100, 0x0101, 0x0105 })
            && EnvCells.RoomsBuildingsShow(Array.Empty<DatBuilding>()).Count == 0;
        Console.WriteLine($"rooms buildings show self-test: {(passed ? "passed" : "FAILED")}");
        return passed ? 0 : 1;
    }

    private static DatBuilding Building(params (ushort Cell, ushort[] Listed)[] portals)
    {
        using var bytes = new MemoryStream();
        using var writer = new BinaryWriter(bytes);
        writer.Write(0x02000001u);
        foreach (var value in new[] { 0f, 0f, 0f, 1f, 0f, 0f, 0f }) writer.Write(value); // origin, rotation
        writer.Write(0u); // leaves
        writer.Write(portals.Length);
        foreach (var (cell, listed) in portals)
        {
            writer.Write((ushort)0); // flags
            writer.Write(cell);
            writer.Write((ushort)0); // the portal's index in that cell
            writer.Write((ushort)listed.Length);
            foreach (var room in listed) writer.Write(room);
            while (bytes.Length % 4 != 0) writer.Write((byte)0);
        }
        var cursor = new DatCursor(bytes.ToArray());
        return DatBuilding.Unpack(ref cursor);
    }
}
