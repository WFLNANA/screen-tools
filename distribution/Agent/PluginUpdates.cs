using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Agent;

internal sealed class PluginUpdates(LocalPaths paths, string hostVersion, Action<Response> report)
{
    private string Folder(string id) => SafePath(paths.Plugins, Id(id));
    private ReleaseFeed Feed() => new(paths.Settings, paths.Cache);

    public static PluginLocal? ReadLocal(string folder)
    {
        try
        {
            var state = Path.Combine(folder, "install-state.json");
            return File.Exists(state) ? Load(state, Json.PluginLocal) : null;
        }
        catch (IOException) { return null; }
        catch (System.Text.Json.JsonException) { return null; }
    }

    private async Task<PluginCatalog> Catalog(ReleaseFeed feed)
    {
        var catalog = await feed.Catalog();
        var data = await feed.Metadata(catalog.Plugins.Path, catalog.Plugins);
        return Read(data, Json.PluginCatalog);
    }

    public async Task<Response> List(bool online)
    {
        using var gate = paths.Lock();
        var local = Directory.Exists(paths.Plugins)
            ? Directory.EnumerateDirectories(paths.Plugins).Select(ReadLocal).OfType<PluginLocal>()
                .ToDictionary(plugin => plugin.Manifest.Id, StringComparer.Ordinal)
            : new Dictionary<string, PluginLocal>(StringComparer.Ordinal);
        PluginListing[] listings = [];
        string? warning = null;
        if (online)
        {
            try { listings = (await Catalog(Feed())).Plugins; }
            catch (Exception ex) when (ex is HttpRequestException or IOException or InvalidDataException or
                System.Text.Json.JsonException or System.Security.Cryptography.CryptographicException or
                OperationCanceledException or ArgumentException)
            {
                warning = "暂时无法刷新插件目录。已安装插件可继续使用。";
            }
        }
        var rows = new List<PluginRow>();
        foreach (var listing in listings.OrderBy(x => x.Order).ThenBy(x => x.Name, StringComparer.Ordinal))
        {
            local.Remove(listing.Id, out var installed);
            rows.Add(Row(listing, installed));
        }
        rows.AddRange(local.Values.Select(installed => Row(installed.Listing with { Versions = [] }, installed)));
        return new(Message: warning, Plugins: rows.ToArray());
    }

    private PluginRow Row(PluginListing listing, PluginLocal? local)
    {
        var latest = Pick(listing, local?.Manifest.Version);
        var rollback = listing.RollbackTo == latest?.Version &&
            listing.RollbackFrom?.Contains(local?.Manifest.Version, StringComparer.Ordinal) == true;
        if (!rollback && local != null && latest != null && Version(latest.Version) <= Version(local.Manifest.Version))
            latest = null;
        var open = local != null && Compatible(hostVersion, local.Manifest.MinHost, local.Manifest.MaxHost);
        return new(listing.Id, listing.Name, listing.Description, listing.Category,
            latest?.Size ?? 0, local?.Manifest.Version, latest?.Version,
            local != null && !open ? Range(local.Manifest.MinHost, local.Manifest.MaxHost) :
                local == null && latest == null && listing.Versions.Length > 0
                    ? Range(listing.Versions[0].MinHost, listing.Versions[0].MaxHost) : null,
            open, rollback, latest?.Notes);
    }

    private static string Range(string min, string? max) => max == null ? min + " 或更高版本" : min + " 至 " + max;

    private PluginVersion? Pick(PluginListing listing, string? installed)
    {
        var versions = listing.Versions.Where(item => Compatible(hostVersion, item.MinHost, item.MaxHost));
        if (installed != null && listing.RollbackFrom?.Contains(installed, StringComparer.Ordinal) == true)
            return versions.FirstOrDefault(item => item.Version == listing.RollbackTo);
        return versions.OrderByDescending(item => Version(item.Version)).FirstOrDefault();
    }

    public async Task<Response> Install(string id, string expected, CancellationToken cancellation)
    {
        using var gate = paths.Lock();
        var folder = Folder(id);
        var installed = ReadLocal(folder);
        var feed = Feed();
        var listing = (await Catalog(feed)).Plugins.SingleOrDefault(item => item.Id == id)
            ?? throw new InvalidDataException("插件已下架或不存在。");
        var version = Pick(listing, installed?.Manifest.Version) ?? throw new InvalidDataException("当前主程序版本没有兼容的插件。");
        var rollback = installed != null && listing.RollbackTo == version.Version &&
            listing.RollbackFrom?.Contains(installed.Manifest.Version, StringComparer.Ordinal) == true;
        if (version.Version != Version(expected).ToString(3) ||
            (installed != null && Version(version.Version) < Version(installed.Manifest.Version) && !rollback))
            throw new InvalidDataException("插件目录已变化，请刷新后重试。");
        var release = Verify(await feed.Metadata(version.Manifest.Path, version.Manifest), Json.PluginRelease, feed.ArtifactKey);
        if (release.Id != id || release.Version != version.Version || release.Protocol != 1 ||
            !Compatible(hostVersion, release.MinHost, release.MaxHost) || release.Package.Size != version.Size)
            throw new InvalidDataException("插件发布信息与签名清单不一致。");

        var versions = SafePath(folder, "versions");
        Directory.CreateDirectory(versions);
        var stage = LocalPaths.TemporaryDirectory(versions);
        try
        {
            long last = 0;
            report(new(Phase: "download"));
            var archive = await feed.Download(release.Package.Path, release.Package.Sha256, release.Package.Size, bytes =>
            {
                var now = Environment.TickCount64;
                if (bytes == release.Package.Size || now - last >= 150)
                {
                    report(new(Progress: (double)bytes / release.Package.Size, Phase: "download"));
                    last = now;
                }
            }, cancellation);
            try
            {
                cancellation.ThrowIfCancellationRequested();
                report(new(Phase: "install"));
                if (!Matches(archive, release.Package.Sha256, release.Package.Size))
                    throw new InvalidDataException("插件包 SHA-256 校验失败。");
                Payloads.ExtractPlugin(archive, stage, release);
            }
            finally { File.Delete(archive); }
            LocalPaths.CommitDirectory(stage, SafePath(versions, Version(release.Version).ToString(3)), release.Files);
            Write(Path.Combine(folder, "install-state.json"), new PluginLocal(listing with { Versions = [] }, release), Json.PluginLocal);
        }
        finally { LocalPaths.RemoveStage(stage); }
        return new(Message: "已安装，可以打开插件。");
    }

    public Response Open(string id)
    {
        using var gate = paths.Lock();
        var folder = Folder(id);
        var local = ReadLocal(folder) ?? throw new InvalidOperationException("插件尚未安装。");
        var release = local.Manifest;
        if (release.Id != id || release.Protocol != 1 || !Compatible(hostVersion, release.MinHost, release.MaxHost))
            throw new InvalidOperationException("当前主程序版本与此插件不兼容。");
        var root = SafePath(folder, "versions/" + Version(release.Version).ToString(3));
        if (!Payloads.VerifiedTree(root, release.Files))
            throw new InvalidDataException("插件文件校验失败，请重新安装。");
        var data = SafePath(folder, "data");
        Directory.CreateDirectory(data);
        return new(Program: SafePath(root, release.Entry), DataDir: data, Version: release.Version);
    }

    public Response Uninstall(string id, bool removeData)
    {
        using var gate = paths.Lock();
        var folder = Folder(id);
        File.Delete(SafePath(folder, "install-state.json"));
        LocalPaths.RemoveStage(SafePath(folder, "versions"));
        if (removeData)
            LocalPaths.RemoveStage(SafePath(folder, "data"));
        return new(Message: "插件已卸载。");
    }
}
