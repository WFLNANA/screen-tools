using System.Text.Json.Serialization;

namespace DeskTools.Releases;

public sealed record Asset(string Path, string Sha256, long Size);
public sealed record PayloadFile(string Path, string Sha256, long Size, long DownloadSize = 0);
public sealed record ToolRelease(string Version, int MinBootstrap, string Notes, PayloadFile[] Files, Asset? Installer = null);
public sealed record PluginRelease(string Id, string Version, string Entry, string MinHost, string? MaxHost,
    PayloadFile[] Files, Asset Package, int Protocol = 1, string? Notes = null);
public sealed record PluginVersion(string Version, string MinHost, string? MaxHost, long Size, Asset Manifest, string? Notes = null);
public sealed record PluginListing(string Id, string Name, string Description, string Category, int Order,
    PluginVersion[] Versions, string? RollbackTo = null, string[]? RollbackFrom = null, Asset? Icon = null,
    string? IconColor = null, string? IconBackgroundColor = null, string? LaunchMode = null, string? UsageHint = null);
public sealed record PluginCatalog(PluginListing[] Plugins);
public sealed record Catalog(string Channel, long Sequence, DateTimeOffset Expires, Asset? Tool, Asset Plugins,
    string[]? RollbackFrom = null);
public sealed record Envelope(byte[] Payload, byte[] Signature);
public sealed record Trust(string Origin, string ArtifactKey, string CatalogKey, string Channel = "stable", bool AllowLoopbackHttp = false);
public sealed record InstallState(string Current, string? Previous = null, string? Pending = null);
public sealed record PluginLocal(PluginListing Listing, PluginRelease Manifest);
public sealed record PluginRow(string Id, string Name, string Description, string Category, long Size,
    string? Installed, string? Available, string? Required, bool CanOpen, bool Rollback, string? Notes = null,
    string? IconFile = null, string? IconColor = null, string? IconBackgroundColor = null,
    string? LaunchMode = null, string? UsageHint = null);
public sealed record Response(bool Ok = true, string? Message = null, string? Current = null,
    string? Version = null, string? Notes = null, long Download = 0, string? Installer = null,
    bool Ready = false, PluginRow[]? Plugins = null, string? Program = null, string? DataDir = null,
    string[]? Incompatible = null, double Progress = -1, string? Phase = null);

public static class PluginUsage
{
    public const string Standalone = "standalone";
    public const string HostFeature = "host-feature";

    public static string Mode(string id, string? configured) =>
        id == "screenshot-ocr" || configured == HostFeature ? HostFeature : Standalone;

    public static string? Hint(string id, string? configured) =>
        !string.IsNullOrWhiteSpace(configured) ? configured.Trim() :
        id == "screenshot-ocr" ? "截图后，在截图工具栏点击「提取文字」。" : null;
}

[JsonSourceGenerationOptions(PropertyNamingPolicy = JsonKnownNamingPolicy.CamelCase)]
[JsonSerializable(typeof(Asset))]
[JsonSerializable(typeof(ToolRelease))]
[JsonSerializable(typeof(PluginRelease))]
[JsonSerializable(typeof(PluginCatalog))]
[JsonSerializable(typeof(Catalog))]
[JsonSerializable(typeof(Envelope))]
[JsonSerializable(typeof(Trust))]
[JsonSerializable(typeof(InstallState))]
[JsonSerializable(typeof(PluginLocal))]
[JsonSerializable(typeof(Response))]
[JsonSerializable(typeof(long))]
public sealed partial class ReleaseJson : JsonSerializerContext;
