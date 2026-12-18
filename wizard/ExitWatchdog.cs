using System.IO;

namespace ACSetupWizard;

/// <summary>
/// Ends setup a bounded time after it asked to exit. The launch-time update's front door waits for
/// setup's exit before it plays, so anything that keeps the process up after the work is done (a
/// window or thread that does not close, a held handle) holds the player at a frozen launch (#8492).
/// The background thread never keeps the process up itself; when it fires it says so in the update
/// log, so a repeat can be diagnosed there.
/// </summary>
internal static class ExitWatchdog
{
    public static readonly TimeSpan Grace = TimeSpan.FromSeconds(30);

    public static void Arm(int exitCode, TimeSpan grace, string? logPath) =>
        Arm(exitCode, grace, logPath, Environment.Exit);

    internal static Thread Arm(int exitCode, TimeSpan grace, string? logPath, Action<int> exit)
    {
        Thread watchdog = new(() =>
        {
            Thread.Sleep(grace);
            if (logPath is not null)
            {
                try
                {
                    File.AppendAllText(logPath, $"{DateTime.Now:yyyy-MM-dd HH:mm:ss} setup was still running "
                                                + $"{grace.TotalSeconds:N0} s after exit {exitCode}; ending it"
                                                + Environment.NewLine);
                }
                catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
                {
                }
            }
            exit(exitCode);
        })
        {
            IsBackground = true,
            Name = "Setup exit watchdog",
        };
        watchdog.Start();
        return watchdog;
    }
}
