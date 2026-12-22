using System.Security.Principal;

namespace ACSetupWizard;

/// <summary>
/// Mattekar installs per user. Run as administrator, Setup leaves files, locks, caches and settings
/// that the player's own account later cannot read or replace (#8985), so it warns (#9053): the
/// window asks before going on, and a run nobody watches or something waits on (--auto, the launch-time
/// update check, a handed-over update, the lobby's Prepare now) only notes it in its log.
/// </summary>
internal static class ElevationWarning
{
    internal enum Response
    {
        None,
        LogOnly,
        Ask,
    }

    internal const string LogLine =
        "[wizard] warning: Setup is running as administrator. Mattekar installs for your own account; files "
        + "written now may not be usable when Mattekar runs normally. Run Setup without \"Run as administrator\".";

    internal const string Heading = "Setup is running as administrator";

    internal const string Message =
        "Mattekar installs for your own Windows account and does not need administrator rights.\n\n"
        + "Running Setup as administrator can leave files that Mattekar cannot use later when it starts "
        + "normally, which breaks updates and launches.\n\n"
        + "Close Setup and start it again without \"Run as administrator\" (on the Compatibility tab of its "
        + "Properties, clear \"Run this program as an administrator\" if it is set).";

    /// <summary>Whether this process runs elevated. A filtered (UAC) token of an administrator account
    /// is not in the Administrators role, so only a real elevation counts.</summary>
    internal static bool IsElevated()
    {
        try
        {
            using WindowsIdentity identity = WindowsIdentity.GetCurrent();
            return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);
        }
        catch (Exception exception) when (exception is System.Security.SecurityException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>What a start with these options does about an elevated run. The uninstaller removes
    /// files rather than creating them, so it is left alone.</summary>
    internal static Response For(StartOptions options, bool elevated)
    {
        if (!elevated || options.Uninstall)
        {
            return Response.None;
        }
        // The lobby's Prepare now waits on the exit code, so it does not stop for a question either.
        if (options.Auto || options.CheckUpdate || options.ApplyUpdate is not null || options.PrepareDatFolder is not null)
        {
            return Response.LogOnly;
        }
        return Response.Ask;
    }

    /// <summary>Ask whether to go on; true to continue (the default button closes Setup).</summary>
    internal static bool AskToContinue()
    {
        CodexDialog dialog = CodexDialog.Question("Mattekar Setup", Heading, Message, "Continue anyway", "Close Setup");
        return dialog.ShowOver(null) == "yes";
    }
}
