using System.Diagnostics;
using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Agent;

internal sealed class ToolUpdates(LocalPaths paths, Action<Response> report)
{
    private string Prepared => Path.Combine(paths.Cache, "prepared-tool.json");
    private InstallState State() => Load(paths.State, Json.InstallState);
    private ReleaseFeed Feed() => new(paths.Settings, paths.Cache);

    public void Register(string version)
    {
        Version(version);
        using var gate = paths.Lock();
        if (!File.Exists(paths.Program(version)))
            throw new FileNotFoundException("安装目录中没有主程序。");
        if (File.Exists(paths.State))
        {
            var state = State();
            if (state.Pending != null)
                throw new InvalidOperationException("请等待当前更新完成。");
            if (Version(state.Current) > Version(version) && File.Exists(paths.Program(state.Current)))
                return;
            Write(paths.State, new InstallState(version, state.Current == version ? state.Previous : state.Current), Json.InstallState);
        }
        else
            Write(paths.State, new InstallState(version), Json.InstallState);
    }

    public async Task<Response> Check(bool prepare)
    {
        using var gate = paths.Lock();
        var state = State();
        var feed = Feed();
        var catalog = await feed.Catalog();
        if (catalog.Tool == null)
            return new(Current: state.Current);

        var signed = await feed.Metadata(catalog.Tool.Path, catalog.Tool);
        var manifest = Verify(signed, Json.ToolRelease, feed.ArtifactKey);
        Validate(manifest);
        var rollback = catalog.RollbackFrom?.Contains(state.Current, StringComparer.Ordinal) == true;
        if (Version(manifest.Version) == Version(state.Current) ||
            (!rollback && Version(manifest.Version) < Version(state.Current)))
            return new(Current: state.Current);
        if (manifest.MinBootstrap > BootstrapVersion)
            return new(Current: state.Current, Version: manifest.Version, Notes: manifest.Notes,
                Installer: manifest.Installer == null ? null : feed.Link(manifest.Installer),
                Message: "此版本需要更新安装引导器。");

        var sources = LocalFiles(state, manifest);
        var missing = manifest.Files.Where(file => !sources.ContainsKey(file.Path))
            .GroupBy(file => file.Sha256).Select(group => group.First()).ToArray();
        var download = missing.Sum(file => file.DownloadSize);
        var ready = File.Exists(Prepared) && File.ReadAllBytes(Prepared).AsSpan().SequenceEqual(signed) &&
            ValidVersion(paths.Version(manifest.Version), manifest.Files);
        var incompatible = Incompatible(manifest.Version);
        if (prepare && !ready)
        {
            await Stage(manifest, sources, feed, download);
            AtomicWrite(Prepared, signed);
            ready = true;
        }
        return new(Current: state.Current, Version: manifest.Version, Notes: manifest.Notes,
            Download: ready ? 0 : download, Ready: ready, Incompatible: incompatible);
    }

    private static void Validate(ToolRelease manifest)
    {
        Version(manifest.Version);
        ValidateFiles(manifest.Files, "ScreenDesk.exe");
        if (manifest.MinBootstrap <= 0 || manifest.Files.Any(file => file.DownloadSize <= 0))
            throw new InvalidDataException("主程序发布清单无效。");
    }

    private string[] Incompatible(string version)
    {
        if (!Directory.Exists(paths.Plugins))
            return [];
        return Directory.EnumerateDirectories(paths.Plugins)
            .Select(PluginUpdates.ReadLocal).OfType<PluginLocal>()
            .Where(local => !Compatible(version, local.Manifest.MinHost, local.Manifest.MaxHost))
            .Select(local => local.Listing.Name).ToArray();
    }

    private Dictionary<string, string> LocalFiles(InstallState state, ToolRelease manifest)
    {
        var sources = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var roots = new[] { state.Current, state.Previous }.OfType<string>().Distinct().Select(paths.Version).ToArray();
        foreach (var file in manifest.Files)
            foreach (var root in roots)
            {
                var candidate = SafePath(root, file.Path);
                if (!Matches(candidate, file.Sha256, file.Size))
                    continue;
                sources[file.Path] = candidate;
                break;
            }
        return sources;
    }

    private async Task Stage(ToolRelease manifest, Dictionary<string, string> sources, ReleaseFeed feed, long total)
    {
        Directory.CreateDirectory(paths.Versions);
        var stage = LocalPaths.TemporaryDirectory(paths.Versions);
        try
        {
            long completed = 0;
            var created = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (var file in manifest.Files)
            {
                var destination = SafePath(stage, file.Path);
                if (sources.TryGetValue(file.Path, out var source) || created.TryGetValue(file.Sha256, out source))
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
                    File.Copy(source, destination);
                }
                else
                {
                    var archive = await feed.Download("objects/" + file.Sha256, file.Sha256, file.DownloadSize,
                        bytes => Progress(completed + bytes, total));
                    try { Payloads.Inflate(archive, destination, file); }
                    finally { File.Delete(archive); }
                    completed += file.DownloadSize;
                }
                if (!Matches(destination, file.Sha256, file.Size))
                    throw new InvalidDataException("暂存文件校验失败：" + file.Path);
                created.TryAdd(file.Sha256, destination);
            }
            LocalPaths.CommitDirectory(stage, paths.Version(manifest.Version), manifest.Files);
        }
        finally { LocalPaths.RemoveStage(stage); }
    }

    private long lastProgress;
    private void Progress(long downloaded, long total)
    {
        var now = Environment.TickCount64;
        if (total > 0 && (downloaded >= total || now - lastProgress >= 150))
        {
            lastProgress = now;
            report(new(Progress: Math.Min(1d, (double)downloaded / total)));
        }
    }

    public void Launch(bool startup, bool failure = false)
    {
        using var gate = paths.WaitForLock().GetAwaiter().GetResult();
        var state = State();
        if (state.Pending != null)
        {
            state = Recover(state);
            File.Delete(paths.Ready);
            File.Delete(Prepared);
        }
        using var process = Start(state.Current, startup, failure: failure);
    }

    public async Task Apply(int hostPid)
    {
        if (hostPid <= 0 || hostPid == Environment.ProcessId)
            throw new InvalidDataException("主程序进程无效。");
        try
        {
            using var host = Process.GetProcessById(hostPid);
            using var timeout = new CancellationTokenSource(TimeSpan.FromMinutes(2));
            await host.WaitForExitAsync(timeout.Token);
        }
        catch (ArgumentException) { }

        using var gate = await paths.WaitForLock();
        var active = State();
        var feed = Feed();
        var catalog = await feed.Catalog();
        var signed = File.ReadAllBytes(Prepared);
        if (catalog.Tool == null)
            throw new InvalidDataException("这个更新已撤回。");
        MatchAsset(signed, catalog.Tool);
        var manifest = Verify(signed, Json.ToolRelease, feed.ArtifactKey);
        Validate(manifest);
        var rollback = catalog.RollbackFrom?.Contains(active.Current, StringComparer.Ordinal) == true;
        if (manifest.MinBootstrap > BootstrapVersion || active.Pending != null ||
            (Version(manifest.Version) <= Version(active.Current) && !rollback) ||
            !ValidVersion(paths.Version(manifest.Version), manifest.Files))
            throw new InvalidDataException("待安装版本未通过校验。");

        var token = Guid.NewGuid().ToString("N");
        File.Delete(paths.Ready);
        var next = new InstallState(manifest.Version, active.Current, token);
        Write(paths.State, next, Json.InstallState);
        Process? process = null;
        try
        {
            process = Start(next.Current, false, token);
            var start = Stopwatch.StartNew();
            while (!process.HasExited && start.Elapsed < TimeSpan.FromSeconds(35))
            {
                if (File.Exists(paths.Ready) && File.ReadAllText(paths.Ready) == token)
                {
                    Write(paths.State, next with { Pending = null }, Json.InstallState);
                    Prune(next);
                    return;
                }
                await Task.Delay(200);
            }
        }
        finally
        {
            if (State().Pending != null)
            {
                if (process?.HasExited == false)
                {
                    process.Kill();
                    process.WaitForExit();
                }
                var previous = Recover(next);
                using var fallback = Start(previous.Current, false, failure: true);
            }
            process?.Dispose();
            File.Delete(paths.Ready);
            File.Delete(Prepared);
        }
    }

    private InstallState Recover(InstallState pending)
    {
        var previous = new InstallState(pending.Previous ?? throw new InvalidDataException("缺少回退版本。"));
        Write(paths.State, previous, Json.InstallState);
        return previous;
    }

    private Process Start(string version, bool startup, string? token = null, bool failure = false)
    {
        var directory = paths.Version(version);
        var start = new ProcessStartInfo(paths.Program(version))
        {
            UseShellExecute = false, WorkingDirectory = directory
        };
        if (startup)
            start.ArgumentList.Add("--startup");
        foreach (var variable in new[] { "QT_QPA_PLATFORM", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH",
                     "DESKTOOLS_READY_PATH", "DESKTOOLS_READY_TOKEN", "DESKTOOLS_UPDATE_FAILED", "DESKTOOLS_PORTABLE" })
            start.Environment.Remove(variable);
        start.Environment["DESKTOOLS_INSTALLED"] = "1";
        var launcher = Path.Combine(paths.App, "简助手.exe");
        start.Environment["DESKTOOLS_LAUNCHER_PATH"] = File.Exists(launcher) ? launcher : Path.Combine(paths.App, "Launcher.exe");
        start.Environment["DESKTOOLS_RELEASE_HELPER"] = Path.Combine(paths.App, "UpdateHelper.exe");
        if (token != null)
        {
            start.Environment["DESKTOOLS_READY_PATH"] = paths.Ready;
            start.Environment["DESKTOOLS_READY_TOKEN"] = token;
        }
        if (failure)
            start.Environment["DESKTOOLS_UPDATE_FAILED"] = "1";
        return Process.Start(start) ?? throw new InvalidOperationException("无法启动简助手。");
    }

    private static bool ValidVersion(string root, PayloadFile[] files) =>
        Payloads.VerifiedTree(root, files);

    private void Prune(InstallState state)
    {
        foreach (var directory in Directory.EnumerateDirectories(paths.Versions))
        {
            var name = Path.GetFileName(directory);
            if (name == state.Current || name == state.Previous)
                continue;
            try
            {
                if (File.GetAttributes(directory).HasFlag(FileAttributes.ReparsePoint))
                    continue;
                var oldStage = name.StartsWith(".staging-", StringComparison.Ordinal) &&
                    Directory.GetLastWriteTimeUtc(directory) < DateTime.UtcNow.AddDays(-1);
                if (oldStage || (System.Version.TryParse(name, out var version) && version.ToString() == name))
                    LocalPaths.RemoveStage(directory);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
    }
}
