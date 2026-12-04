using System.Text.Json;
using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Admin;

public sealed partial class ReleaseStore
{
    public void SetTool(string channel, string action, string version)
    {
        lock (gate)
        {
            var current = GetChannel(channel).State;
            switch (action)
            {
                case "publish":
                    RequireArtifact("tool", "", version);
                    if (current.Tool != null && Version(version) < Version(current.Tool))
                        throw new InvalidDataException("发布较早版本请使用回退。");
                    Publish(channel, current with { Tool = version, RollbackFrom = null });
                    return;
                case "withdraw" when current.Tool == version:
                    Publish(channel, current with { Tool = null, RollbackFrom = null });
                    return;
                case "rollback" when current.Tool != null:
                    RequireArtifact("tool", "", version);
                    if (Version(version) >= Version(current.Tool))
                        throw new InvalidDataException("请选择较早的可用版本。");
                    var affected = Artifacts().Where(x => x.Kind == "tool" && Version(x.Version) > Version(version)
                        && Version(x.Version) <= Version(current.Tool)).Select(x => x.Version).ToArray();
                    Publish(channel, current with { Tool = version, RollbackFrom = affected });
                    return;
                default:
                    throw new InvalidDataException("该渠道没有可以执行此操作的工具版本。");
            }
        }
    }

    public void SetPlugin(string channel, string action, string id, string version)
    {
        lock (gate)
        {
            var draft = Plugins().SingleOrDefault(x => x.Id == id)
                ?? throw new InvalidDataException("请先创建插件目录条目。");
            var current = GetChannel(channel).State;
            var listings = current.PublishedListings ?? new Dictionary<string, PluginEntry>();
            var plugin = current.Plugins.GetValueOrDefault(id, new([]));
            switch (action)
            {
                case "publish":
                    RequireArtifact("plugin", id, version);
                    plugin = new(plugin.Versions.Append(version).Distinct().ToArray());
                    listings.TryAdd(id, draft);
                    break;
                case "withdraw" when plugin.Versions.Contains(version):
                    plugin = new(plugin.Versions.Where(x => x != version).ToArray());
                    break;
                case "rollback":
                    RequireArtifact("plugin", id, version);
                    var affected = plugin.Versions.Where(x => Version(x) > Version(version)).ToArray();
                    if (affected.Length == 0)
                        throw new InvalidDataException("此插件没有比目标版本更新的已发布版本。");
                    plugin = new(plugin.Versions.Except(affected).Append(version).Distinct().ToArray(), version, affected);
                    break;
                default:
                    throw new InvalidDataException("该渠道没有可以执行此操作的插件版本。");
            }
            current.Plugins[id] = plugin;
            Publish(channel, current with { PublishedListings = listings });
        }
    }

    public void Republish(string channel)
    {
        lock (gate)
            Publish(channel, GetChannel(channel).State with { PublishedListings = Plugins().ToDictionary(item => item.Id) });
    }

    public void RenewDue()
    {
        foreach (var channel in new[] { "stable", "preview" })
            lock (gate)
            {
                SynchronizeIfPresent(channel);
                var record = GetChannel(channel);
                if (record.Expires is null || record.Expires <= DateTimeOffset.UtcNow.AddDays(4))
                    Publish(channel, record.State);
            }
    }

    public PluginCatalog Preview(string channel)
    {
        var selections = GetChannel(channel).State;
        return new(Plugins().Where(plugin => plugin.Visible)
            .Select(plugin => Listing(plugin, selections.Plugins.GetValueOrDefault(plugin.Id)))
            .OrderBy(item => item.Order).ThenBy(item => item.Name, StringComparer.Ordinal).ToArray());
    }

    private PluginListing Listing(PluginEntry plugin, PluginChannel? selection)
    {
        var versions = (selection?.Versions ?? []).Select(version => RequireArtifact("plugin", plugin.Id, version))
            .OrderByDescending(release => Version(release.Version))
            .Select(release => new PluginVersion(release.Version, release.MinHost!, release.MaxHost, release.Size, release.Manifest, release.Notes))
            .ToArray();
        return new(plugin.Id, plugin.Name, plugin.Description, plugin.Category, plugin.Order, versions,
            selection?.RollbackTo, selection?.RollbackFrom, plugin.Icon, plugin.IconColor, plugin.IconBackgroundColor,
            PluginUsage.Mode(plugin.Id, plugin.LaunchMode), PluginUsage.Hint(plugin.Id, plugin.UsageHint));
    }

    private void Publish(string channel, ChannelState state)
    {
        var sequence = checked(GetChannel(channel).Sequence + 1);
        Asset? tool = null;
        if (state.Tool != null)
        {
            var entry = RequireArtifact("tool", "", state.Tool);
            var signed = File.ReadAllBytes(SafePath(archive, entry.Manifest.Path));
            MatchAsset(signed, entry.Manifest);
            var release = Verify(signed, Json.ToolRelease, artifactKey);
            CopyPublic(release.Installer!);
            foreach (var file in release.Files.DistinctBy(item => item.Sha256))
            {
                var relative = "objects/" + file.Sha256;
                var source = SafePath(archive, relative);
                var destination = SafePath(PublicRoot, relative);
                if (!File.Exists(destination))
                {
                    using var input = File.OpenRead(source);
                    SaveObject(input, destination, file);
                }
                else if (new FileInfo(destination).Length != file.DownloadSize)
                    throw new InvalidDataException("公开更新对象大小不一致。");
            }
            CopyPublic(entry.Manifest);
            tool = entry.Manifest;
        }
        var listings = (state.PublishedListings ?? []).Values.Where(plugin => plugin.Visible).Select(plugin =>
                Listing(plugin, state.Plugins.GetValueOrDefault(plugin.Id)))
            .Where(plugin => plugin.Versions.Length > 0).OrderBy(plugin => plugin.Order).ToArray();
        foreach (var plugin in listings)
        {
            if (plugin.Icon != null)
                CopyPublic(plugin.Icon);
            foreach (var version in plugin.Versions)
            {
                var signed = File.ReadAllBytes(SafePath(archive, version.Manifest.Path));
                MatchAsset(signed, version.Manifest);
                var release = Verify(signed, Json.PluginRelease, artifactKey);
                CopyPublic(release.Package);
                CopyPublic(version.Manifest);
            }
        }
        var pluginBytes = Encode(new PluginCatalog(listings), Json.PluginCatalog);
        var pluginCatalogue = $"catalog/plugins/{channel}-{sequence}.json";
        var pluginPath = SafePath(PublicRoot, pluginCatalogue);
        AtomicWrite(pluginPath, pluginBytes);
        var expires = DateTimeOffset.UtcNow.AddDays(14);
        var index = new Catalog(channel, sequence, expires, tool, Describe(pluginPath, pluginCatalogue), state.RollbackFrom);
        var indexBytes = Sign(index, Json.Catalog, File.ReadAllText(catalogKeyPath));
        Exec("""
            INSERT INTO channels(name,state,sequence,expires,index_bytes) VALUES($0,$1,$2,$3,$4)
            ON CONFLICT(name) DO UPDATE SET state=excluded.state,sequence=excluded.sequence,
                expires=excluded.expires,index_bytes=excluded.index_bytes
            """, channel, JsonSerializer.Serialize(state), sequence, expires.ToString("O"), indexBytes);
        SynchronizeIfPresent(channel);
    }

    private void SynchronizeIfPresent(string channel)
    {
        var signed = Rows("SELECT index_bytes FROM channels WHERE name=$0", row => (byte[])row.GetValue(0), channel).SingleOrDefault();
        if (signed != null)
        {
            var path = SafePath(PublicRoot, $"catalog/{channel}.json");
            if (!File.Exists(path) || !File.ReadAllBytes(path).AsSpan().SequenceEqual(signed))
                AtomicWrite(path, signed);
        }
    }

    private Artifact RequireArtifact(string kind, string id, string version) =>
        Artifacts().FirstOrDefault(item => item.Kind == kind && item.Id == id && item.Version == version)
        ?? throw new InvalidDataException("请先上传并验证对应版本。");

    private void CopyPublic(Asset asset)
    {
        using var input = File.OpenRead(SafePath(archive, asset.Path));
        SaveFile(input, asset, PublicRoot);
    }
}
