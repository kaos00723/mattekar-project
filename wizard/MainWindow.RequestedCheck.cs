namespace ACSetupWizard;

// The lobby's Check for updates (#8201, --check-for-updates) and a handed-over run's answers when nothing is
// installed: the launch-time check stays silent, but a check the player asked for says what it found.
public partial class MainWindow
{
    /// <summary>The answer to the lobby's Check for updates when it offers no update; the launch-time
    /// check stays silent.</summary>
    private void ReportRequestedCheck(CodexDialog dialog)
    {
        if (_opts.CheckRequested && !Headless)
        {
            dialog.Topmost = true;
            dialog.ShowOver(null);
        }
    }

    /// <summary>A handed-over run whose recheck cannot confirm the version the player accepted.</summary>
    private async Task ReportAcceptedNotConfirmedAsync(string accepted, string current, string why)
    {
        if (!Headless)
        {
            CodexDialog dialog = UpdateNotFinishedDialog(accepted, current, why);
            dialog.Topmost = true;
            if (dialog.ShowOver(null) == "yes")
            {
                await SupportLogs.SaveAndShowAsync(Root, null, null);
            }
        }
    }

    internal static CodexDialog CheckRequestedDialog(string message) =>
        CodexDialog.Message("Mattekar update", "Check for updates", message);
}
