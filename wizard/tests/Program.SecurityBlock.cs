using System.ComponentModel;
using ACSetupWizard;

internal static partial class Program
{
    // #8405: Windows Security quarantining the staged updater surfaced as "the file contains a
    // virus or potentially unwanted software"; setup shows calm text for that block instead.
    private static Task WindowsSecurityBlockIsRecognised()
    {
        const string Raw = "Operation did not complete successfully because the file contains a virus or "
                         + "potentially unwanted software. : 'C:\\updater\\2026.12.14.3\\Mattekar.exe'.";
        True(WindowsSecurityBlock.Caused(new IOException(Raw, unchecked((int)0x800700E1))),
             "a write refused as infected (HRESULT 0x800700E1)");
        True(WindowsSecurityBlock.Caused(new IOException(Raw, unchecked((int)0x800700E2))),
             "a file deleted as infected (HRESULT 0x800700E2)");
        True(WindowsSecurityBlock.Caused(new Win32Exception(225)), "a start refused (ERROR_VIRUS_INFECTED)");
        True(WindowsSecurityBlock.Caused(new Win32Exception(226)), "a start refused (ERROR_VIRUS_DELETED)");
        True(WindowsSecurityBlock.Caused(new IOException("could not download setup/Mattekar.exe after 3 attempts",
                                                         new IOException(Raw, unchecked((int)0x800700E1)))),
             "a block wrapped by the downloader's retry");
        True(WindowsSecurityBlock.Caused(new AggregateException(new HttpRequestException("reset"),
                                                                new Win32Exception(225))),
             "a block among parallel failures");

        False(WindowsSecurityBlock.Caused(null), "no exception");
        False(WindowsSecurityBlock.Caused(new IOException("in use", unchecked((int)0x80070020))),
              "a sharing violation");
        False(WindowsSecurityBlock.Caused(new UnauthorizedAccessException("denied")), "access denied");
        False(WindowsSecurityBlock.Caused(new Win32Exception(2)), "a missing file");
        False(WindowsSecurityBlock.Caused(new HttpRequestException("timed out")), "a network failure");

        foreach (string text in new[]
                 {
                     WindowsSecurityBlock.Stopped, WindowsSecurityBlock.HowToAllow,
                     MainWindow.UpdateBlockedBySecurityDialogText("2026.12.14.3", "2026.12.13.3"),
                 })
        {
            False(text.Contains("virus", StringComparison.OrdinalIgnoreCase)
                  || text.Contains("unwanted", StringComparison.OrdinalIgnoreCase),
                  $"the player's text stays calm: {text}");
        }
        return Task.CompletedTask;
    }
}
