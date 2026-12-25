using System.Globalization;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization.Metadata;
using System.Text.RegularExpressions;

namespace DeskTools.Releases;

public static partial class ReleaseIO
{
    public const int MetadataLimit = 4 * 1024 * 1024;
    public const int BootstrapVersion = 2;
    public const long FileLimit = 2L * 1024 * 1024 * 1024;
    public static readonly ReleaseJson Json = ReleaseJson.Default;

    public static Version Version(string text)
    {
        if (!VersionPattern().IsMatch(text) || !System.Version.TryParse(text, out var version))
            throw new InvalidDataException("版本号必须为主版本.次版本.修订版本。");
        return version;
    }

    public static string Id(string text)
    {
        if (!Identifier().IsMatch(text))
            throw new InvalidDataException("插件 ID 无效。");
        return text;
    }

    public static string Channel(string text) => text is "stable" or "preview"
        ? text : throw new InvalidDataException("发布渠道无效。");

    public static bool Compatible(string host, string min, string? max) =>
        Version(host) >= Version(min) && (max == null || Version(host) <= Version(max));

    public static string Hash(string text)
    {
        if (!DigestPattern().IsMatch(text))
            throw new InvalidDataException("SHA-256 无效。");
        return text;
    }

    public static string SafePath(string root, string relative)
    {
        if (relative.Length > 240 || relative.Split('/').Any(segment =>
            !PathSegment().IsMatch(segment) || segment.EndsWith('.') || segment.EndsWith(' ') ||
            ReservedWindowsName().IsMatch(segment.Split('.')[0]) || segment is "." or ".."))
            throw new InvalidDataException("文件路径无效：" + relative);

        root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        var path = Path.Combine(root, relative.Replace('/', Path.DirectorySeparatorChar));
        for (var current = path; current != root; current = Path.GetDirectoryName(current)!)
        {
            if ((File.Exists(current) || Directory.Exists(current)) &&
                File.GetAttributes(current).HasFlag(FileAttributes.ReparsePoint))
                throw new InvalidDataException("文件路径包含链接：" + relative);
        }
        return path;
    }

    public static void ValidateFiles(PayloadFile[] files, string entry)
    {
        if (files.Length is 0 or > 10_000)
            throw new InvalidDataException("文件清单大小无效。");
        var paths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var file in files)
        {
            SafePath(Path.GetTempPath().TrimEnd(Path.DirectorySeparatorChar), file.Path);
            Hash(file.Sha256);
            if (!paths.Add(file.Path) || file.Size < 0 || file.Size > FileLimit ||
                file.DownloadSize < 0 || file.DownloadSize > FileLimit)
                throw new InvalidDataException("文件清单无效：" + file.Path);
        }
        if (!paths.Contains(entry) || paths.Any(path =>
            path.Split('/').SkipLast(1).Select((_, i) => string.Join("/", path.Split('/').Take(i + 1))).Any(paths.Contains)))
            throw new InvalidDataException("入口文件缺失或文件路径冲突。");
    }

    public static bool Matches(string path, string hash, long size)
    {
        if (!File.Exists(path) || new FileInfo(path).Length != size)
            return false;
        using var input = File.OpenRead(path);
        return Digest(SHA256.HashData(input)) == hash;
    }

    public static Asset Describe(string path, string relative)
    {
        using var input = File.OpenRead(path);
        return new(relative, Digest(SHA256.HashData(input)), input.Length);
    }

    public static string Digest(byte[] bytes) => Convert.ToHexStringLower(bytes);

    public static T Read<T>(byte[] bytes, JsonTypeInfo<T> type) =>
        JsonSerializer.Deserialize(bytes, type) ?? throw new InvalidDataException("JSON 内容为空。");

    public static T Load<T>(string path, JsonTypeInfo<T> type, FileShare share = FileShare.Read)
    {
        using var input = new FileStream(path, FileMode.Open, FileAccess.Read, share);
        if (input.Length > MetadataLimit)
            throw new InvalidDataException("元数据过大。");
        return JsonSerializer.Deserialize(input, type) ?? throw new InvalidDataException("JSON 内容为空。");
    }

    public static byte[] Encode<T>(T value, JsonTypeInfo<T> type) => JsonSerializer.SerializeToUtf8Bytes(value, type);

    public static void Write<T>(string path, T value, JsonTypeInfo<T> type) => AtomicWrite(path, Encode(value, type));

    public static void AtomicWrite(string path, byte[] bytes)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))!);
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var output = new FileStream(temporary, FileMode.CreateNew))
            {
                output.Write(bytes);
                output.Flush(flushToDisk: true);
            }
            File.Move(temporary, path, overwrite: true);
        }
        finally { File.Delete(temporary); }
    }

    public static byte[] Sign<T>(T value, JsonTypeInfo<T> type, string privateKey)
    {
        using var key = ECDsa.Create();
        key.ImportFromPem(privateKey);
        RequireReleaseKey(key);
        var payload = Encode(value, type);
        return Encode(new Envelope(payload, key.SignData(payload, HashAlgorithmName.SHA256,
            DSASignatureFormat.IeeeP1363FixedFieldConcatenation)), Json.Envelope);
    }

    public static T Verify<T>(byte[] bytes, JsonTypeInfo<T> type, string publicKey)
    {
        if (bytes.Length > MetadataLimit)
            throw new InvalidDataException("签名元数据过大。");
        var envelope = Read(bytes, Json.Envelope);
        using var key = ECDsa.Create();
        key.ImportFromPem(publicKey);
        RequireReleaseKey(key);
        if (!key.VerifyData(envelope.Payload, envelope.Signature, HashAlgorithmName.SHA256,
                DSASignatureFormat.IeeeP1363FixedFieldConcatenation))
            throw new InvalidDataException("发布签名校验失败。");
        return Read(envelope.Payload, type);
    }

    private static void RequireReleaseKey(ECDsa key)
    {
        if (key.ExportParameters(false).Curve.Oid.Value != "1.2.840.10045.3.1.7")
            throw new InvalidDataException("发布密钥必须为 ECDSA P-256。");
    }

    public static void MatchAsset(byte[] bytes, Asset asset)
    {
        Hash(asset.Sha256);
        if (bytes.LongLength != asset.Size || Digest(SHA256.HashData(bytes)) != asset.Sha256)
            throw new InvalidDataException("发布文件哈希校验失败。");
    }

    [GeneratedRegex(@"\A(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\z")]
    private static partial Regex VersionPattern();
    [GeneratedRegex(@"\A[a-z0-9][a-z0-9-]{0,63}\z")]
    private static partial Regex Identifier();
    [GeneratedRegex(@"\A[a-f0-9]{64}\z")]
    private static partial Regex DigestPattern();
    [GeneratedRegex(@"\A[^\p{C}\\/:*?""<>|]+\z")]
    private static partial Regex PathSegment();
    [GeneratedRegex(@"\A(CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])\z", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex ReservedWindowsName();
}
