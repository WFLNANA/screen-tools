using System.IO.Compression;
using System.Text.Json;
using DeskTools.Releases;
using Microsoft.AspNetCore.Identity;
using Microsoft.Data.Sqlite;
using static DeskTools.Releases.ReleaseIO;

namespace DeskTools.Admin;

public sealed record UserAccount(string Name, string Role, string Hash);
public sealed record PluginEntry(string Id, string Name, string Description, string Category, int Order, bool Visible,
    Asset? Icon = null, string? IconColor = null, string? IconBackgroundColor = null,
    string? LaunchMode = null, string? UsageHint = null);
public sealed record Artifact(string Kind, string Id, string Version, Asset Manifest, string Detail, long Size,
    string? MinHost = null, string? MaxHost = null, string? Notes = null);
public sealed record Operation(string Time, string User, string Action, string Target, string Result);
public sealed record PluginChannel(string[] Versions, string? RollbackTo = null, string[]? RollbackFrom = null);
public sealed record ChannelState(string? Tool, Dictionary<string, PluginChannel> Plugins,
    string[]? RollbackFrom = null, Dictionary<string, PluginEntry>? PublishedListings = null);
public sealed record ChannelRecord(string Name, ChannelState State, DateTimeOffset? Expires, long Sequence);

public sealed partial class ReleaseStore
{
    private readonly string database;
    private readonly string artifactKey;
    private readonly string catalogKeyPath;
    private readonly string archive;
    private readonly object gate = new();
    private readonly PasswordHasher<string> hasher = new();
    public string PublicRoot { get; }
    public string PrivateRoot { get; }

    public ReleaseStore(IConfiguration config)
    {
        var root = Path.GetFullPath(config["Release:Root"] ?? "data");
        PublicRoot = Path.Combine(root, "public");
        PrivateRoot = Path.Combine(root, "private");
        archive = Path.Combine(PrivateRoot, "artifacts");
        Directory.CreateDirectory(PublicRoot);
        Directory.CreateDirectory(archive);
        database = new SqliteConnectionStringBuilder { DataSource = Path.Combine(PrivateRoot, "releases.db") }.ToString();
        artifactKey = File.ReadAllText(config["Release:ArtifactPublicKey"] ?? Path.Combine(PrivateRoot, "artifact.pub.pem"));
        catalogKeyPath = config["Release:CatalogPrivateKey"] ?? Path.Combine(PrivateRoot, "catalog.key.pem");

        using var db = Connect();
        using var command = db.CreateCommand();
        command.CommandText = """
            PRAGMA journal_mode = WAL;
            CREATE TABLE IF NOT EXISTS users(name TEXT PRIMARY KEY, role TEXT NOT NULL, hash TEXT NOT NULL);
            CREATE TABLE IF NOT EXISTS plugins(id TEXT PRIMARY KEY, document TEXT NOT NULL);
            CREATE TABLE IF NOT EXISTS artifacts(kind TEXT NOT NULL, id TEXT NOT NULL, version TEXT NOT NULL,
                document TEXT NOT NULL, PRIMARY KEY(kind,id,version));
            CREATE TABLE IF NOT EXISTS channels(name TEXT PRIMARY KEY, state TEXT NOT NULL,
                sequence INTEGER NOT NULL, expires TEXT NOT NULL, index_bytes BLOB NOT NULL);
            CREATE TABLE IF NOT EXISTS audit(at TEXT NOT NULL, user TEXT NOT NULL, action TEXT NOT NULL,
                target TEXT NOT NULL, result TEXT NOT NULL);
            """;
        command.ExecuteNonQuery();
        SynchronizeIfPresent("stable");
        SynchronizeIfPresent("preview");
    }

    private SqliteConnection Connect()
    {
        var db = new SqliteConnection(database);
        db.Open();
        return db;
    }

    private static SqliteCommand Command(SqliteConnection db, string sql, params object[] values)
    {
        var command = db.CreateCommand();
        command.CommandText = sql;
        for (var i = 0; i < values.Length; i++)
            command.Parameters.AddWithValue("$" + i, values[i]);
        return command;
    }

    private List<T> Rows<T>(string sql, Func<SqliteDataReader, T> read, params object[] values)
    {
        using var db = Connect();
        using var command = Command(db, sql, values);
        using var reader = command.ExecuteReader();
        List<T> results = [];
        while (reader.Read())
            results.Add(read(reader));
        return results;
    }

    private void Exec(string sql, params object[] values)
    {
        using var db = Connect();
        using var command = Command(db, sql, values);
        command.ExecuteNonQuery();
    }

    private static T Decode<T>(string value) => JsonSerializer.Deserialize<T>(value) ?? throw new InvalidDataException("记录为空。");

    public IEnumerable<UserAccount> Users() =>
        Rows("SELECT name,role,hash FROM users ORDER BY name", row => new UserAccount(row.GetString(0), row.GetString(1), row.GetString(2)));

    public UserAccount? Authenticate(string name, string password)
    {
        var item = Rows("SELECT name,role,hash FROM users WHERE name=$0",
            row => new UserAccount(row.GetString(0), row.GetString(1), row.GetString(2)), name).SingleOrDefault();
        return item != null && hasher.VerifyHashedPassword(item.Name, item.Hash, password) != PasswordVerificationResult.Failed ? item : null;
    }

    public void SaveUser(string name, string role, string password, bool? create = null)
    {
        Id(name);
        if (role is not ("admin" or "maintainer") || password.Length is < 14 or > 128)
            throw new InvalidDataException("角色无效，密码需要 14 至 128 字符。");
        lock (gate)
        {
            var current = Users().ToArray();
            var exists = current.Any(user => user.Name == name);
            if (create == true && exists)
                throw new InvalidDataException("账号已存在，请从列表编辑。");
            if (create == false && !exists)
                throw new InvalidDataException("要编辑的账号不存在。");
            if (role != "admin" && current.Count(user => user.Role == "admin") == 1 &&
                current.Any(user => user.Name == name && user.Role == "admin"))
                throw new InvalidDataException("请保留至少一个管理员。");
            Exec("""
                INSERT INTO users(name,role,hash) VALUES($0,$1,$2)
                ON CONFLICT(name) DO UPDATE SET role=excluded.role,hash=excluded.hash
                """, name, role, hasher.HashPassword(name, password));
        }
    }

    public PluginEntry[] Plugins() => Rows("SELECT document FROM plugins ORDER BY id",
        row => Decode<PluginEntry>(row.GetString(0))).ToArray();

    public Artifact[] Artifacts() => Rows("SELECT document FROM artifacts ORDER BY kind,id",
        row => Decode<Artifact>(row.GetString(0))).OrderBy(x => x.Kind).ThenBy(x => x.Id)
        .ThenByDescending(x => Version(x.Version)).ToArray();

    public Operation[] History(string? from, string? through, string? user, string? channel, string? result) =>
        Rows("""
            SELECT at,user,action,target,result FROM audit
            WHERE ($0='' OR at >= $0) AND ($1='' OR at < $1) AND ($2='' OR user=$2)
              AND ($3='' OR instr(target,$3 || '/')=1)
              AND ($4='' OR ($4='ok' AND result='成功') OR ($4='error' AND result<>'成功'))
            ORDER BY rowid DESC LIMIT 250
            """, row => new Operation(row.GetString(0), row.GetString(1), row.GetString(2), row.GetString(3), row.GetString(4)),
            from ?? "", through ?? "", user ?? "", channel ?? "", result ?? "").ToArray();

    public void Backup(string path)
    {
        var destination = Path.GetFullPath(path);
        var relative = Path.GetRelativePath(PublicRoot, destination);
        if (File.Exists(destination) || relative == "." ||
            !(relative == ".." || relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal)))
            throw new InvalidOperationException("请选择公开目录之外的新备份文件。");
        using var source = Connect();
        using var output = new SqliteConnection(new SqliteConnectionStringBuilder { DataSource = destination }.ToString());
        output.Open();
        source.BackupDatabase(output);
    }

    public void Log(string user, string action, string target, string result) =>
        Exec("INSERT INTO audit(at,user,action,target,result) VALUES($0,$1,$2,$3,$4)",
            DateTimeOffset.UtcNow.ToString("O"), user, action, target, result);

    public ChannelRecord GetChannel(string name) => Rows(
        "SELECT state,expires,sequence FROM channels WHERE name=$0",
        row => new ChannelRecord(name, Decode<ChannelState>(row.GetString(0)), DateTimeOffset.Parse(row.GetString(1)), row.GetInt64(2)),
        Channel(name)).SingleOrDefault() ?? new(name, new(null, new()), null, 0);

    public void SavePlugin(PluginEntry plugin, Stream? icon, long iconLength = 0, bool? create = null)
    {
        Id(plugin.Id);
        if (string.IsNullOrWhiteSpace(plugin.Name) || plugin.Name.Length > 80 ||
            plugin.Description.Length > 500 || plugin.Category.Length > 40)
            throw new InvalidDataException("请填写插件名称，描述最多 500 字。");
        lock (gate)
        {
            var existing = Plugins().SingleOrDefault(x => x.Id == plugin.Id);
            if (create == true && existing != null)
                throw new InvalidDataException("插件 ID 已存在，请从列表编辑。");
            if (create == false && existing == null)
                throw new InvalidDataException("要编辑的插件不存在。");
            if (plugin.LaunchMode is not (null or PluginUsage.Standalone or PluginUsage.HostFeature))
                throw new InvalidDataException("请选择有效的插件使用方式。");
            var launchMode = PluginUsage.Mode(plugin.Id, plugin.LaunchMode ?? existing?.LaunchMode);
            if (plugin.LaunchMode != null && plugin.LaunchMode != launchMode)
                throw new InvalidDataException("截图 OCR 的使用方式须为功能扩展。");
            var usageHint = launchMode == PluginUsage.HostFeature
                ? PluginUsage.Hint(plugin.Id, plugin.UsageHint ?? existing?.UsageHint) : null;
            if (launchMode == PluginUsage.HostFeature && (usageHint is null || usageHint.Length > 160))
                throw new InvalidDataException("请填写功能扩展的使用入口，最多 160 字。");
            var iconColor = plugin.IconColor == null ? existing?.IconColor : PluginColor(plugin.IconColor, "图标颜色");
            var iconBackgroundColor = plugin.IconBackgroundColor == null ? existing?.IconBackgroundColor :
                PluginColor(plugin.IconBackgroundColor, "图标背景色");
            var reference = existing?.Icon;
            if (icon != null)
            {
                if (iconLength is < PluginIconImage.HeaderSize or > PluginIconImage.MaxBytes)
                    throw new InvalidDataException("图标须为 256 KiB 以内的 PNG。");
                var data = Metadata(icon, iconLength);
                if (!PluginIconImage.IsSupportedPng(data))
                    throw new InvalidDataException("图标须为宽高不超过 1024 像素的 PNG。");
                var hash = Digest(System.Security.Cryptography.SHA256.HashData(data));
                var relative = $"icons/{hash}.png";
                AtomicWrite(SafePath(archive, relative), data);
                reference = new(relative, hash, data.LongLength);
            }
            Exec("""
                INSERT INTO plugins(id,document) VALUES($0,$1)
                ON CONFLICT(id) DO UPDATE SET document=excluded.document
                """, plugin.Id, JsonSerializer.Serialize(plugin with
                {
                    Icon = reference, IconColor = iconColor, IconBackgroundColor = iconBackgroundColor,
                    LaunchMode = launchMode, UsageHint = usageHint
                }));
        }
    }

    private static string? PluginColor(string value, string name)
    {
        if (value.Length == 0)
            return null;
        if (value.Length != 7 || value[0] != '#' || !value.Skip(1).All(char.IsAsciiHexDigit))
            throw new InvalidDataException($"{name}须使用 #RRGGBB 格式。");
        return value.ToUpperInvariant();
    }

    public string? PluginIconPath(string id)
    {
        var icon = Plugins().FirstOrDefault(plugin => plugin.Id == id)?.Icon;
        if (icon == null)
            return null;
        var path = SafePath(archive, icon.Path);
        return File.Exists(path) ? path : null;
    }

    public void ImportTool(Stream bundle)
    {
        using var zip = new ZipArchive(bundle, ZipArchiveMode.Read, leaveOpen: true);
        var manifest = zip.GetEntry("manifest.json") ?? throw new InvalidDataException("发布包缺少 manifest.json。");
        var signed = Metadata(manifest.Open(), manifest.Length);
        var release = Verify(signed, Json.ToolRelease, artifactKey);
        Version(release.Version);
        ValidateFiles(release.Files, "ScreenDesk.exe");
        if (release.MinBootstrap < 1 || release.Files.Any(file => file.DownloadSize <= 0))
            throw new InvalidDataException("主程序发布清单无效。");
        var installer = release.Installer ?? throw new InvalidDataException("缺少完整安装包。");
        if (installer.Path != $"releases/{release.Version}/DeskTools-Setup-{release.Version}-x64.exe")
            throw new InvalidDataException("完整安装包路径无效。");
        var relative = $"releases/{release.Version}/manifest.json";
        lock (gate)
        {
            EnsureNew("tool", "", release.Version);
            var installEntry = zip.GetEntry("setup.exe") ?? throw new InvalidDataException("缺少 setup.exe。");
            using (var input = installEntry.Open())
                SaveFile(input, installer, archive);
            foreach (var file in release.Files.DistinctBy(file => file.Sha256))
            {
                var objectName = "objects/" + file.Sha256;
                var stored = SafePath(archive, objectName);
                if (!File.Exists(stored))
                {
                    var objectEntry = zip.GetEntry(objectName) ?? throw new InvalidDataException("缺少更新对象：" + file.Path);
                    using var input = objectEntry.Open();
                    SaveObject(input, stored, file);
                }
                else
                    VerifyObject(stored, file);
            }
            var descriptor = StoreManifest(relative, signed);
            Insert(new("tool", "", release.Version, descriptor, release.Notes, installer.Size));
        }
    }

    public void ImportPlugin(Stream manifest, long length, Stream bundle, string? expectedPlugin = null)
    {
        var signed = Metadata(manifest, length);
        var release = Verify(signed, Json.PluginRelease, artifactKey);
        Id(release.Id);
        if (expectedPlugin != null && release.Id != expectedPlugin)
            throw new InvalidDataException("签名清单中的插件 ID 与当前选择不一致。");
        Version(release.Version);
        if (!Compatible(release.MinHost, release.MinHost, release.MaxHost) ||
            release.Package.Path != $"plugins/{release.Id}/{release.Version}/plugin.zip")
            throw new InvalidDataException("插件发布清单无效。");
        lock (gate)
        {
            EnsureNew("plugin", release.Id, release.Version);
            var package = SaveFile(bundle, release.Package, archive);
            var stage = Path.Combine(PrivateRoot, "verify-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(stage);
            try { Payloads.ExtractPlugin(package, stage, release); }
            finally { Directory.Delete(stage, recursive: true); }
            var descriptor = StoreManifest($"plugins/{release.Id}/{release.Version}/manifest.json", signed);
            Insert(new("plugin", release.Id, release.Version, descriptor, release.Entry, release.Package.Size,
                release.MinHost, release.MaxHost, release.Notes));
        }
    }

    private void EnsureNew(string kind, string id, string version)
    {
        if (Artifacts().Any(item => item.Kind == kind && item.Id == id && item.Version == version))
            throw new InvalidOperationException("该版本已验证，产物固定。请使用新的版本号。");
    }

    private void Insert(Artifact item) => Exec("INSERT INTO artifacts VALUES($0,$1,$2,$3)",
        item.Kind, item.Id, item.Version, JsonSerializer.Serialize(item));

    private Asset StoreManifest(string relative, byte[] content)
    {
        var file = SafePath(archive, relative);
        AtomicWrite(file, content);
        return Describe(file, relative);
    }

    private static byte[] Metadata(Stream stream, long length)
    {
        using (stream)
        {
            if (length <= 0 || length > MetadataLimit)
                throw new InvalidDataException("元数据大小无效。");
            using var buffer = new MemoryStream();
            Payloads.CopyBounded(stream, buffer, length);
            return buffer.ToArray();
        }
    }

    private static void VerifyObject(string packed, PayloadFile file)
    {
        if (new FileInfo(packed).Length != file.DownloadSize)
            throw new InvalidDataException("更新对象压缩大小错误。");
        using var input = new GZipStream(File.OpenRead(packed), CompressionMode.Decompress);
        using var hash = System.Security.Cryptography.IncrementalHash.CreateHash(System.Security.Cryptography.HashAlgorithmName.SHA256);
        var buffer = new byte[128 * 1024];
        long count = 0;
        for (int read; (read = input.Read(buffer)) > 0;)
        {
            count += read;
            if (count > file.Size)
                throw new InvalidDataException("更新对象解压大小超出清单。");
            hash.AppendData(buffer, 0, read);
        }
        if (count != file.Size || Digest(hash.GetHashAndReset()) != file.Sha256)
            throw new InvalidDataException("更新对象内容校验失败。");
    }

    private static void SaveObject(Stream input, string destination, PayloadFile file) =>
        WriteBinary(destination, input, file.DownloadSize, temporary => VerifyObject(temporary, file));

    private static string SaveFile(Stream input, Asset expected, string root)
    {
        var path = SafePath(root, expected.Path);
        Hash(expected.Sha256);
        if (!Matches(path, expected.Sha256, expected.Size))
            WriteBinary(path, input, expected.Size, temporary =>
            {
                if (!Matches(temporary, expected.Sha256, expected.Size))
                    throw new InvalidDataException("文件 SHA-256 与清单不一致。");
            });
        return path;
    }

    private static void WriteBinary(string path, Stream input, long size, Action<string> verify)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var output = File.Create(temporary))
                Payloads.CopyBounded(input, output, size);
            verify(temporary);
            File.Move(temporary, path, overwrite: true);
        }
        finally { File.Delete(temporary); }
    }
}
