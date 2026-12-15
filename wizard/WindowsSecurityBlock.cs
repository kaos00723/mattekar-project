using System.ComponentModel;

namespace ACSetupWizard;

/// <summary>Windows Security (Defender, or another antivirus) stopped a file from being written or
/// started: Win32 ERROR_VIRUS_INFECTED (225) or ERROR_VIRUS_DELETED (226), which .NET surfaces as an
/// IOException with HRESULT 0x800700E1 / 0x800700E2 or a Win32Exception with the native code.
/// The OS text for it ("contains a virus or potentially unwanted software") alarms a player, so
/// they read the calm text here instead; the raw message stays in the logs (#8405).</summary>
internal static class WindowsSecurityBlock
{
    private const int ErrorVirusInfected = 225;
    private const int ErrorVirusDeleted = 226;

    /// <summary>What happened, in a player's words.</summary>
    public const string Stopped = "Windows Security stopped a Mattekar file from being saved or started.";

    /// <summary>How the player lets it through.</summary>
    public const string HowToAllow = "To allow it, open Windows Security, go to Protection history, select "
                                   + "the blocked Mattekar item and choose Allow (or Restore).";

    /// <summary>True when exception, or any exception it wraps, is that block.</summary>
    public static bool Caused(Exception? exception)
    {
        for (int depth = 0; exception is not null && depth < 16; depth++)
        {
            if (IsBlockCode(exception.HResult)
                || exception is Win32Exception win32 && IsBlockCode(win32.NativeErrorCode))
            {
                return true;
            }
            if (exception is AggregateException aggregate)
            {
                return aggregate.InnerExceptions.Any(Caused);
            }
            exception = exception.InnerException;
        }
        return false;
    }

    /// <summary>A Win32 error code, or an HRESULT wrapping one (FACILITY_WIN32).</summary>
    private static bool IsBlockCode(int code)
    {
        int win32 = (code & unchecked((int)0xFFFF0000)) == unchecked((int)0x80070000) ? code & 0xFFFF : code;
        return win32 is ErrorVirusInfected or ErrorVirusDeleted;
    }
}
