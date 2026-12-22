namespace DatPipe;

/// <summary>FileReplace keeps an export alive past a briefly held or leftover file (#9056): a held
/// scratch file does not make cleanup throw, a leftover fixed-name temp file does not block an
/// atomic write, and a replace waits out a short hold on the target.</summary>
internal static class FileReplaceTests
{
    public static int Run()
    {
        var failures = new List<string>();
        void Check(bool value, string message) { if (!value) failures.Add(message); }
        var root = Path.Combine(Path.GetTempPath(), $"datpipe-file-replace-{Guid.NewGuid():N}");
        Directory.CreateDirectory(root);
        try
        {
            // An antivirus scan holding a decoded PNG in a scratch tree: cleanup leaves it, no throw.
            var scratch = Path.Combine(root, "scratch");
            var held = Path.Combine(scratch, "nested", "held.png");
            Directory.CreateDirectory(Path.GetDirectoryName(held)!);
            File.WriteAllBytes(held, [1, 2, 3]);
            using (new FileStream(held, FileMode.Open, FileAccess.Read, FileShare.None))
            {
                try
                {
                    FileReplace.TryDelete(scratch);
                }
                catch (Exception error)
                {
                    failures.Add($"cleanup of a held scratch tree threw {error.GetType().Name}");
                }
                Check(File.Exists(held), "the held file stays behind");
            }
            FileReplace.TryDelete(scratch);
            Check(!Directory.Exists(scratch), "the released scratch tree is removed");

            // A read-only, held fixed-name temp left by an elevated run does not block the write.
            var target = Path.Combine(root, "out.bin");
            var leftover = target + ".tmp";
            File.WriteAllBytes(leftover, [9]);
            File.SetAttributes(leftover, FileAttributes.ReadOnly);
            using (new FileStream(leftover, FileMode.Open, FileAccess.Read, FileShare.None))
            {
                FileReplace.WriteAtomic(target, temporary => File.WriteAllBytes(temporary, [1]));
            }
            File.SetAttributes(leftover, FileAttributes.Normal);
            Check(File.ReadAllBytes(target) is [1], "the write lands despite the leftover temp");

            // A target held for a moment (no delete sharing) is replaced once the hold ends.
            var hold = new FileStream(target, FileMode.Open, FileAccess.Read, FileShare.Read);
            using (new Timer(_ => hold.Dispose(), null, 120, Timeout.Infinite))
            {
                FileReplace.WriteAtomic(target, temporary => File.WriteAllBytes(temporary, [2]));
            }
            hold.Dispose();
            Check(File.ReadAllBytes(target) is [2], "the replace waits out a short hold");

            // A hold that outlasts the retries fails the write, keeps the old file and its temp is gone.
            using (new FileStream(target, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                try
                {
                    FileReplace.WriteAtomic(target, temporary => File.WriteAllBytes(temporary, [3]));
                    failures.Add("a replace over a target held past every retry succeeded");
                }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException)
                {
                }
            }
            Check(File.ReadAllBytes(target) is [2], "a failed replace keeps the previous file");
            Check(Directory.GetFiles(root, "out.bin.*.tmp").Length == 0, "no unique temp file is left behind");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            failures.Add($"unexpected {error.GetType().Name}: {error.Message}");
        }
        finally
        {
            FileReplace.TryDelete(root);
        }
        foreach (var failure in failures) Console.Error.WriteLine("file replace: " + failure);
        Console.WriteLine($"file replace self-test: {(failures.Count == 0 ? "passed" : "FAILED")}");
        return failures.Count == 0 ? 0 : 1;
    }
}
