using System.Text;
using DeskTools.Agent;
using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

if (args.Length == 0)
    return 2;
using var writer = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false)) { AutoFlush = true };
void Report(Response response) => writer.WriteLine(Encoding.UTF8.GetString(Encode(response, Json.Response)));

var app = AppContext.BaseDirectory;
var paths = new LocalPaths(app, Environment.GetEnvironmentVariable("DESKTOOLS_PORTABLE") == "1");
var tool = new ToolUpdates(paths, Report);
using var downloadCancellation = new CancellationTokenSource();
try
{
    switch (args)
    {
        case ["keygen", var prefix]:
            BuildAssets.Keys(prefix);
            break;
        case ["pack-tool", var stage, var repo, var version, var notes, var bootstrap]:
            BuildAssets.Tool(stage, repo, version, File.ReadAllText(notes), int.Parse(bootstrap));
            break;
        case ["seal-tool", var repo, var version, var installer, var key]:
            BuildAssets.SealTool(repo, version, installer, key);
            break;
        case ["pack-plugin", var stage, var repo, var id, var version, var entry, var min, var max, var key, .. var notes]
            when notes.Length <= 1:
            BuildAssets.Plugin(stage, repo, id, version, entry, min, max == "-" ? null : max, key,
                notes.Length == 0 ? null : File.ReadAllText(notes[0]));
            break;
        case ["register", var version]:
            tool.Register(version);
            break;
        case ["launch"] or ["launch", "--startup"]:
            tool.Launch(args.Length == 2);
            break;
        case ["check"] or ["prepare"]:
            Report(await tool.Check(args[0] == "prepare"));
            break;
        case ["apply", var pid]:
            await tool.Apply(int.Parse(pid));
            break;
        case ["plugins", var host, var mode] when mode is "offline" or "online":
            Report(await new PluginUpdates(paths, host, Report).List(mode == "online"));
            break;
        case ["plugin-install", var host, var id, var expected]:
            _ = Task.Run(() =>
            {
                if (Console.ReadLine() == "cancel")
                    try { downloadCancellation.Cancel(); } catch (ObjectDisposedException) { }
            });
            Report(await new PluginUpdates(paths, host, Report).Install(id, expected, downloadCancellation.Token));
            break;
        case ["plugin-open", var host, var id]:
            Report(new PluginUpdates(paths, host, Report).Open(id));
            break;
        case ["plugin-uninstall", var host, var id, var data] when data is "keep" or "remove":
            Report(new PluginUpdates(paths, host, Report).Uninstall(id, data == "remove"));
            break;
        default:
            throw new ArgumentException("未知的发布工具命令或参数。");
    }
    return 0;
}
catch (OperationCanceledException) when (args[0] == "plugin-install")
{
    Report(new(Ok: false, Message: downloadCancellation.IsCancellationRequested ? "下载已取消。" : "下载超时，可以重试。"));
    return 1;
}
catch (Exception ex)
{
    if (args[0] == "apply")
    {
        try { tool.Launch(false, failure: true); } catch (Exception) { }
    }
    Report(new(Ok: false, Message: ex.Message));
    return 1;
}
