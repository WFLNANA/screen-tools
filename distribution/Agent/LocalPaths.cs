using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Agent;

internal sealed class LocalPaths
{
    public string App { get; }
    public string Root { get; }
    public string Cache => Path.Combine(Root, "Cache");
    public string Plugins => Path.Combine(Root, "Plugins");
    public string Settings => Path.Combine(App, "release-trust.json");
    public string State => Path.Combine(App, "install-state.json");
    public string Ready => Path.Combine(App, "update-ready.json");
    public string Versions => Path.Combine(App, "versions");
    public string Version(string version) => SafePath(Versions, ReleaseIO.Version(version).ToString(3));
    public LocalPaths(string app, bool portable)
    {
        App = Path.TrimEndingDirectorySeparator(Path.GetFullPath(app));
        var local = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "DeskTools");
        Root = portable ? Path.Combine(local, "Portable") :
            string.Equals(App, Path.Combine(local, "App"), StringComparison.OrdinalIgnoreCase) ? local :
            SafePath(App, "Data");
    }

    public string Program(string version)
    {
        var folder = Version(version);
        var localized = SafePath(folder, "简助手.exe");
        return File.Exists(localized) ? localized : SafePath(folder, "ScreenDesk.exe");
    }

    public IDisposable Lock() => Lock(Path.Combine(Cache, "operation.lock"));

    private static IDisposable Lock(string path)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        try { return new FileStream(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
        catch (IOException ex) { throw new IOException("另一个安装或更新任务正在进行，请稍后重试。", ex); }
    }

    public Task<IDisposable> WaitForLock() => WaitForLock(Path.Combine(Cache, "operation.lock"));

    internal static async Task<IDisposable> WaitForLock(string path)
    {
        var started = Environment.TickCount64;
        while (true)
        {
            try { return Lock(path); }
            catch (IOException) when (Environment.TickCount64 - started < 30_000)
            {
                await Task.Delay(200);
            }
        }
    }

    public static string TemporaryDirectory(string parent)
    {
        var directory = SafePath(parent, ".staging-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        return directory;
    }

    public static void CommitDirectory(string stage, string destination, PayloadFile[] files)
    {
        if (Directory.Exists(destination))
        {
            if (Payloads.VerifiedTree(destination, files))
                return;
            var quarantine = destination + ".invalid-" + Guid.NewGuid().ToString("N");
            Directory.Move(destination, quarantine);
            try { Directory.Move(stage, destination); }
            catch
            {
                Directory.Move(quarantine, destination);
                throw;
            }
            try { RemoveStage(quarantine); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return;
        }
        Directory.Move(stage, destination);
    }

    public static void RemoveStage(string stage)
    {
        if (Directory.Exists(stage))
            Directory.Delete(stage, recursive: true);
    }
}
