namespace DatPipe;

/// <summary>Atomic output replacement and scratch cleanup that survive a briefly held file.
/// Antivirus and the search indexer open a freshly written file for a moment, and an earlier
/// elevated run can leave an admin-owned leftover behind: a fixed temp name then fails every later
/// run, and a cleanup that throws fails an export that already wrote valid outputs (#9056).</summary>
internal static class FileReplace
{
    private const int MoveAttempts = 5;
    private const int BackoffMilliseconds = 50;

    /// <summary>A temp path beside the target that no other run or process can share.</summary>
    internal static string TemporaryPathFor(string target) =>
        $"{target}.{Environment.ProcessId}.{Guid.NewGuid():N}.tmp";

    /// <summary>Move source over destination, retrying a transient lock or access failure a few
    /// times with a short backoff; the last failure is rethrown.</summary>
    internal static void Move(string source, string destination)
    {
        for (var attempt = 1; ; ++attempt)
        {
            try
            {
                File.Move(source, destination, overwrite: true);
                return;
            }
            catch (Exception error) when (attempt < MoveAttempts && IsTransient(error))
            {
                Thread.Sleep(BackoffMilliseconds * attempt);
            }
        }
    }

    /// <summary>Write the target through a unique temp file, then move it into place. A failed
    /// write or move removes the temp file (best effort) and rethrows, so a crash or lock never
    /// leaves a partial file at the target.</summary>
    internal static void WriteAtomic(string path, Action<string> writeTemporary)
    {
        var temporary = TemporaryPathFor(path);
        try
        {
            writeTemporary(temporary);
            Move(temporary, path);
        }
        catch
        {
            TryDelete(temporary);
            throw;
        }
    }

    /// <summary>Delete a file whose presence would be wrong (a stale output), retrying a transient
    /// hold a few times; the last failure is rethrown so the export fails rather than ship it.</summary>
    internal static void Delete(string path)
    {
        for (var attempt = 1; ; ++attempt)
        {
            try
            {
                File.Delete(path);
                return;
            }
            catch (Exception error) when (attempt < MoveAttempts && IsTransient(error))
            {
                Thread.Sleep(BackoffMilliseconds * attempt);
            }
        }
    }

    /// <summary>Delete a file or a directory tree without throwing: a scratch cleanup must never
    /// fail the export or hide the error already on its way out. A held or protected entry is left
    /// behind with a warning on stderr.</summary>
    internal static void TryDelete(string path)
    {
        try
        {
            if (Directory.Exists(path))
            {
                Directory.Delete(path, recursive: true);
            }
            else
            {
                File.Delete(path);
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            Console.Error.WriteLine($"datpipe: warning: could not remove {path}: {error.Message}");
        }
    }

    private static bool IsTransient(Exception error) =>
        error is UnauthorizedAccessException
        || (error is IOException && error is not FileNotFoundException && error is not DirectoryNotFoundException);
}
