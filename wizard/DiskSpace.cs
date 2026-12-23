using System.IO;

namespace ACSetupWizard;

/// <summary>
/// The disk space Mattekar needs (#9275), in the GB Windows shows (1 GB = 2^30 bytes). Measured on
/// release 2026.12.22.1: a first install ends at 16.7 (release 10.8, generated files 4.2, world set
/// 1.5, world map 0.1). An update needs up to 15.1 beside the installed version until that one is
/// removed: nearly every release rewrites the two large containers (9.3), and the rest can all change. Files shared by hardlink are
/// counted once: the default roots are on the Windows profile's drive, which is NTFS.
/// </summary>
internal static class DiskSpace
{
    /// <summary>What a first install asks for: the welcome page and the system check's warning. It
    /// stays above what the install itself refuses below, the release plus <see cref="InstallAllowanceBytes"/>.</summary>
    public const int InstallGigabytes = 21;

    /// <summary>What the welcome page says an update needs free while it installs.</summary>
    public const int UpdateGigabytes = 16;

    /// <summary>Room beyond the release itself: the generated files, the world set and the world map
    /// (5.9 on 2026.12.22.1), plus headroom.</summary>
    public const long InstallAllowanceBytes = 8L << 30;

    /// <summary>Room beyond an update's changed release files. The installed version keeps its own
    /// generated files and world set until it is removed, so the update can need all of its own (5.8).</summary>
    public const long UpdateAllowanceBytes = 6L << 30;

    /// <summary>Room beyond the release files for the whole run. Each extra source
    /// (<see cref="DatFolderSlots.ExtraInputs"/>) gets a full set of generated files that shares nothing
    /// with the others.</summary>
    public static long AllowanceBytes(bool update, int extraSources) =>
        (update ? UpdateAllowanceBytes : InstallAllowanceBytes) + extraSources * UpdateAllowanceBytes;

    /// <summary>A drive as the player knows it: "drive C".</summary>
    public static string DriveLabel(DriveInfo drive) => $"drive {drive.Name.TrimEnd('\\').TrimEnd(':')}";

    /// <summary>What the player reads when the drive is too full, or null when it has room.</summary>
    public static string? Problem(string driveLabel, long available, long needed) => available >= needed ? null
        : $"There is not enough free disk space on {driveLabel}. Mattekar needs about "
          + $"{(needed + (1L << 30) - 1) >> 30} GB free, and it has {available >> 30} GB.";

    /// <summary>Refuse, before anything is written, when the root's drive has less than needed free.</summary>
    public static void Require(string root, long needed)
    {
        DriveInfo drive = new(Path.GetPathRoot(Path.GetFullPath(root))!);
        if (Problem(DriveLabel(drive), drive.AvailableFreeSpace, needed) is string problem)
        {
            throw new SetupRefusalException(problem);
        }
    }
}
