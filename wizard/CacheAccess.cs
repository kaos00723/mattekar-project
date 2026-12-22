using System.IO;

namespace ACSetupWizard;

/// <summary>
/// Recovery helpers for wizard-owned cache files and directories left unreadable or unwritable
/// by an earlier elevated or other-account run (#8987). Access-denied failures on caches are
/// treated as cache misses: the unusable entry is moved aside (and deleted best-effort) so a
/// fresh copy can be built, or skipped without failing Setup.
/// </summary>
internal static class CacheAccess
{
    private const int ErrorAccessDenied = 5;
    private const int FacilityWin32Mask = unchecked((int)0xFFFF0000);
    private const int FacilityWin32 = unchecked((int)0x80070000);
    private const string SetAsideMarker = ".unusable-";

    /// <summary>True when exception is UnauthorizedAccessException or an IOException whose
    /// HResult (or wrapped inner exception) is ERROR_ACCESS_DENIED (0x80070005).</summary>
    internal static bool IsAccessDenied(Exception? exception)
    {
        for (int depth = 0; exception is not null && depth < 8; depth++)
        {
            if (exception is UnauthorizedAccessException)
            {
                return true;
            }
            if (exception is not IOException io)
            {
                return false;
            }
            if (IsAccessDeniedHResult(io.HResult))
            {
                return true;
            }
            exception = io.InnerException;
        }
        return false;
    }

    private static bool IsAccessDeniedHResult(int hResult)
    {
        int win32 = (hResult & FacilityWin32Mask) == FacilityWin32 ? hResult & 0xFFFF : hResult;
        return win32 == ErrorAccessDenied;
    }

    /// <summary>Move an unusable cache file out of the way (or delete it directly when NTFS
    /// denies renaming a file whose write-attributes right is denied) and clean up best-effort.
    /// Does not gate on File.Exists, which returns false when access is denied.
    /// Returns true if the original path is now clear.</summary>
    internal static bool SetAsideFile(string path)
    {
        string aside = $"{path}{SetAsideMarker}{Guid.NewGuid():N}";
        try
        {
            File.Move(path, aside);
            TryDeleteFile(aside);
            return true;
        }
        catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException)
        {
            return false;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
        try
        {
            File.Delete(path);
            return !File.Exists(path);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>Move an unusable cache directory out of the way (or delete it when empty and
    /// NTFS denies renaming due to denied attributes/SYNCHRONIZE) and clean up best-effort.
    /// Does not gate on Directory.Exists, which returns false when access is denied.
    /// Returns true if the original path is now clear.</summary>
    internal static bool SetAsideDirectory(string path)
    {
        string trimmed = Path.TrimEndingDirectorySeparator(path);
        string? parent = Path.GetDirectoryName(trimmed);
        string name = Path.GetFileName(trimmed);
        if (string.IsNullOrEmpty(parent) || string.IsNullOrEmpty(name))
        {
            return false;
        }
        string aside = Path.Combine(parent, $"{name}{SetAsideMarker}{Guid.NewGuid():N}");
        try
        {
            Directory.Move(trimmed, aside);
            TryDeleteDirectory(aside);
            return true;
        }
        catch (Exception error) when (error is DirectoryNotFoundException or FileNotFoundException)
        {
            return false;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
        // NTFS denies MoveFileW when SYNCHRONIZE/WriteAttributes is denied on the directory,
        // while RemoveDirectoryW succeeds on an empty directory via parent FILE_DELETE_CHILD.
        try
        {
            Directory.Delete(trimmed, recursive: false);
            return true;
        }
        catch (Exception error) when (error is DirectoryNotFoundException or FileNotFoundException)
        {
            return false;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
        if (!IsConfirmedPlainDirectory(trimmed))
        {
            return false;
        }
        TryDeleteChildren(trimmed);
        try
        {
            Directory.Delete(trimmed, recursive: false);
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>True only when path is positively confirmed to be a plain directory (not a
    /// reparse point). Returns false if missing, a reparse point, or attributes cannot be read.</summary>
    private static bool IsConfirmedPlainDirectory(string path)
    {
        try
        {
            FileAttributes attributes = File.GetAttributes(path);
            return attributes.HasFlag(FileAttributes.Directory)
                && !attributes.HasFlag(FileAttributes.ReparsePoint);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>Verify that this account can create and remove a file in directory, throwing
    /// UnauthorizedAccessException if directory denies writes.</summary>
    internal static void VerifyDirectoryWritable(string directory)
    {
        string probe = Path.Combine(directory, $".write-probe-{Guid.NewGuid():N}");
        using (new FileStream(probe, FileMode.CreateNew, FileAccess.Write, FileShare.None,
                              1, FileOptions.DeleteOnClose))
        {
        }
    }

    /// <summary>True when path appears in its parent directory listing even if Exists() returns
    /// false due to a read-denied ACL.</summary>
    internal static bool HasDirectoryEntry(string path)
    {
        string trimmed = Path.TrimEndingDirectorySeparator(path);
        string? parent = Path.GetDirectoryName(trimmed);
        string name = Path.GetFileName(trimmed);
        if (string.IsNullOrEmpty(parent) || string.IsNullOrEmpty(name) || !Directory.Exists(parent))
        {
            return false;
        }
        try
        {
            return new DirectoryInfo(parent).EnumerateFileSystemInfos(name).Any();
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    /// <summary>Remove a cache or temporary file, setting it aside if deletion is denied.</summary>
    internal static void DeleteOrSetAsideFile(string path)
    {
        try
        {
            TryClearReadOnly(path);
            File.Delete(path);
            return;
        }
        catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException)
        {
            return;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
        SetAsideFile(path);
    }

    /// <summary>Best-effort removal of leftover set-aside files beside path.</summary>
    internal static void CleanUpSetAsideFiles(string path)
    {
        string? parent = Path.GetDirectoryName(path);
        string name = Path.GetFileName(path);
        if (string.IsNullOrEmpty(parent) || string.IsNullOrEmpty(name) || !Directory.Exists(parent))
        {
            return;
        }
        try
        {
            foreach (string leftover in Directory.EnumerateFiles(parent, $"{name}{SetAsideMarker}*"))
            {
                TryDeleteFile(leftover);
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
    }

    /// <summary>Best-effort removal of leftover set-aside directories beside path.</summary>
    internal static void CleanUpSetAsideDirectories(string path)
    {
        string trimmed = Path.TrimEndingDirectorySeparator(path);
        string? parent = Path.GetDirectoryName(trimmed);
        string name = Path.GetFileName(trimmed);
        if (string.IsNullOrEmpty(parent) || string.IsNullOrEmpty(name) || !Directory.Exists(parent))
        {
            return;
        }
        try
        {
            foreach (string leftover in Directory.EnumerateDirectories(parent, $"{name}{SetAsideMarker}*"))
            {
                TryDeleteDirectory(leftover);
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
    }

    /// <summary>Replace target with source. When target is read-only or denies overwrite, clears
    /// ReadOnly or moves target aside first so a fresh file owned by this account takes its place.</summary>
    internal static void ReplaceFile(string source, string target, bool restoreOnFailure = false)
    {
        try
        {
            File.Move(source, target, overwrite: true);
            return;
        }
        catch (Exception error) when (IsAccessDenied(error))
        {
            if (TryClearReadOnly(target))
            {
                try
                {
                    File.Move(source, target, overwrite: true);
                    return;
                }
                catch (Exception retryError) when (IsAccessDenied(retryError))
                {
                }
            }
            string aside = $"{target}{SetAsideMarker}{Guid.NewGuid():N}";
            try
            {
                File.Move(target, aside);
            }
            catch (Exception missingError) when (missingError is FileNotFoundException or DirectoryNotFoundException)
            {
                throw error;
            }
            catch (Exception moveError) when (!restoreOnFailure && IsAccessDenied(moveError))
            {
                File.Delete(target);
                File.Move(source, target, overwrite: true);
                return;
            }
            try
            {
                File.Move(source, target, overwrite: true);
            }
            catch (Exception) when (restoreOnFailure && !File.Exists(target) && File.Exists(aside))
            {
                try
                {
                    File.Move(aside, target);
                }
                catch (Exception restoreError) when (restoreError is IOException or UnauthorizedAccessException)
                {
                }
                throw;
            }
            TryDeleteFile(aside);
        }
    }

    /// <summary>Atomically write a cache file, replacing or setting aside an unwritable entry.
    /// Returns false (with error) on access-denied or I/O failure instead of throwing.</summary>
    internal static bool TryWriteFile(string path, byte[] bytes, out string? error)
    {
        string? directory = Path.GetDirectoryName(path);
        string temporary = $"{path}.{Guid.NewGuid():N}.tmp";
        try
        {
            if (!string.IsNullOrEmpty(directory))
            {
                Directory.CreateDirectory(directory);
            }
            CleanUpSetAsideFiles(path);
            using (FileStream stream = new(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                stream.Write(bytes);
                stream.Flush(flushToDisk: true);
            }
            ReplaceFile(temporary, path, restoreOnFailure: false);
            error = null;
            return true;
        }
        catch (Exception exception) when (IsAccessDenied(exception) || exception is IOException)
        {
            error = exception.Message;
            return false;
        }
        finally
        {
            TryDeleteFile(temporary);
        }
    }

    internal static void TryDeleteFile(string path)
    {
        try
        {
            TryClearReadOnly(path);
            File.Delete(path);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
    }

    internal static void TryDeleteDirectory(string path)
    {
        try
        {
            // Non-recursive delete removes an empty directory or a directory reparse point itself
            // without ever traversing into a link target.
            Directory.Delete(path, recursive: false);
            return;
        }
        catch (Exception error) when (error is DirectoryNotFoundException or FileNotFoundException)
        {
            return;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
        // Never recursively enumerate a directory unless it is positively confirmed not to be
        // a reparse point (fail closed when attributes cannot be read).
        if (!IsConfirmedPlainDirectory(path))
        {
            return;
        }
        TryDeleteChildren(path);
        try
        {
            Directory.Delete(path, recursive: false);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
    }

    private static void TryDeleteChildren(string path)
    {
        try
        {
            DirectoryInfo directory = new(path);
            foreach (FileSystemInfo entry in directory.EnumerateFileSystemInfos("*", new EnumerationOptions
            {
                AttributesToSkip = 0,
                IgnoreInaccessible = true,
            }))
            {
                if (entry.Attributes.HasFlag(FileAttributes.ReparsePoint))
                {
                    try
                    {
                        entry.Delete();
                    }
                    catch (Exception error) when (error is IOException or UnauthorizedAccessException)
                    {
                    }
                }
                else if (entry is DirectoryInfo child)
                {
                    TryDeleteDirectory(child.FullName);
                }
                else
                {
                    TryDeleteFile(entry.FullName);
                }
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
        }
    }

    private static bool TryClearReadOnly(string path)
    {
        try
        {
            FileInfo info = new(path);
            if (!info.Exists || info.Attributes.HasFlag(FileAttributes.ReparsePoint)
                || !info.Attributes.HasFlag(FileAttributes.ReadOnly))
            {
                return false;
            }
            info.Attributes &= ~FileAttributes.ReadOnly;
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
