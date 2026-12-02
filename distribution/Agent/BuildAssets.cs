using System.IO.Compression;
using System.Security.Cryptography;
using DeskTools.Releases;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Agent;

internal static class BuildAssets
{
    public static void Keys(string prefix)
    {
        using var key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
        Create(prefix + ".key.pem", key.ExportPkcs8PrivateKeyPem());
        Create(prefix + ".pub.pem", key.ExportSubjectPublicKeyInfoPem());
    }

    private static void Create(string path, string content)
    {
        using var output = new StreamWriter(new FileStream(path, FileMode.CreateNew));
        output.Write(content);
    }

    public static void Tool(string stage, string repo, string version, string notes, int bootstrap)
    {
        Version(version);
        var files = Files(stage).Select(file => Compress(stage, repo, file)).ToArray();
        ValidateFiles(files, "ScreenDesk.exe");
        var folder = Path.Combine(repo, "releases", version);
        Write(Path.Combine(folder, "layout.json"), new ToolRelease(version, bootstrap, notes, files), Json.ToolRelease);
    }

    public static void SealTool(string repo, string version, string installer, string key)
    {
        Version(version);
        var relative = $"releases/{version}/DeskTools-Setup-{version}-x64.exe";
        var destination = SafePath(Path.GetFullPath(repo), relative);
        var folder = Path.GetDirectoryName(destination)!;
        var release = Load(Path.Combine(folder, "layout.json"), Json.ToolRelease);
        if (release.Version != version)
            throw new InvalidDataException("版本与安装包路径不一致。");
        if (!string.Equals(Path.GetFullPath(installer), destination, StringComparison.OrdinalIgnoreCase))
            File.Copy(installer, destination, overwrite: true);
        var signed = Sign(release with { Installer = Describe(destination, relative) }, Json.ToolRelease, File.ReadAllText(key));
        AtomicWrite(Path.Combine(folder, "manifest.json"), signed);
        File.Delete(Path.Combine(folder, "layout.json"));
    }

    public static void Plugin(string stage, string repo, string id, string version, string entry,
        string minHost, string? maxHost, string key, string? notes)
    {
        Id(id);
        Version(version);
        if (!Compatible(minHost, minHost, maxHost))
            throw new InvalidDataException("插件兼容版本范围无效。");
        stage = Path.GetFullPath(stage);
        var files = Files(stage).ToArray();
        ValidateFiles(files, entry);
        if (!entry.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) || !files.Any(x => x.Path == "plugin.json"))
            throw new InvalidDataException("插件包需要 EXE 入口和 plugin.json。");
        var relative = $"plugins/{id}/{version}/plugin.zip";
        var destination = SafePath(Path.GetFullPath(repo), relative);
        var folder = Path.GetDirectoryName(destination)!;
        Directory.CreateDirectory(folder);
        var temporary = destination + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var zip = ZipFile.Open(temporary, ZipArchiveMode.Create))
                foreach (var file in files)
                    zip.CreateEntryFromFile(SafePath(stage, file.Path), file.Path, CompressionLevel.SmallestSize);
            File.Move(temporary, destination, overwrite: true);
        }
        finally { File.Delete(temporary); }
        var release = new PluginRelease(id, version, entry, minHost, maxHost, files, Describe(destination, relative), Notes: notes);
        AtomicWrite(Path.Combine(folder, "manifest.json"), Sign(release, Json.PluginRelease, File.ReadAllText(key)));
    }

    private static IEnumerable<PayloadFile> Files(string stage)
    {
        stage = Path.GetFullPath(stage);
        var options = new EnumerationOptions { RecurseSubdirectories = true, AttributesToSkip = FileAttributes.ReparsePoint };
        return Directory.EnumerateFiles(stage, "*", options).Order(StringComparer.Ordinal).Select(path =>
        {
            var relative = Path.GetRelativePath(stage, path).Replace(Path.DirectorySeparatorChar, '/');
            var file = Describe(SafePath(stage, relative), relative);
            return new PayloadFile(file.Path, file.Sha256, file.Size);
        });
    }

    private static PayloadFile Compress(string stage, string repo, PayloadFile file)
    {
        var destination = SafePath(Path.GetFullPath(repo), $"objects/{file.Sha256}");
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        if (!File.Exists(destination))
        {
            var temporary = destination + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                using (var input = File.OpenRead(SafePath(Path.GetFullPath(stage), file.Path)))
                using (var output = new GZipStream(File.Create(temporary), CompressionLevel.SmallestSize))
                    Payloads.CopyBounded(input, output, file.Size);
                File.Move(temporary, destination);
            }
            finally { File.Delete(temporary); }
        }
        return file with { DownloadSize = new FileInfo(destination).Length };
    }
}
