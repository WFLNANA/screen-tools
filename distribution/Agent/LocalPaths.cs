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
    public LocalPaths(string app)
    {
        App = Path.TrimEndingDirectorySeparator(Path.GetFullPath(app));
        Root = Path.GetDirectoryName(App)!;
    }

    public IDisposable Lock()
    {
        Directory.CreateDirectory(Cache);
        try { return new FileStream(Path.Combine(Cache, "operation.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None); }
        catch (IOException ex) { throw new IOException("另一个安装或更新任务正在进行，请稍后重试。", ex); }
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
            throw new InvalidDataException("已有版本目录损坏，请先修复或移除该版本。");
        }
        Directory.Move(stage, destination);
    }

    public static void RemoveStage(string stage)
    {
        if (Directory.Exists(stage))
            Directory.Delete(stage, recursive: true);
    }
}
