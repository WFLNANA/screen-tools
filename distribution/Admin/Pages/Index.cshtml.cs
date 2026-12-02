using DeskTools.Releases;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.Mvc.RazorPages;

namespace DeskTools.Admin;

public sealed class IndexModel(ReleaseStore store, ILogger<IndexModel> log) : PageModel
{
    [BindProperty(SupportsGet = true)] public string Tab { get; set; } = "tool";
    [BindProperty(SupportsGet = true)] public string Channel { get; set; } = "stable";
    [BindProperty(SupportsGet = true)] public string? Dialog { get; set; }
    [BindProperty(SupportsGet = true)] public string? Edit { get; set; }
    [BindProperty(SupportsGet = true)] public string? Plugin { get; set; }
    [BindProperty(SupportsGet = true)] public string? Q { get; set; }
    [BindProperty(SupportsGet = true)] public DateOnly? From { get; set; }
    [BindProperty(SupportsGet = true)] public DateOnly? Through { get; set; }
    [BindProperty(SupportsGet = true)] public string? Author { get; set; }
    [BindProperty(SupportsGet = true)] public string? PublishedChannel { get; set; }
    [BindProperty(SupportsGet = true)] public string? Outcome { get; set; }
    [TempData] public string? Notice { get; set; }
    [TempData] public bool Failed { get; set; }
    public bool Admin => User.IsInRole("admin");
    public Artifact[] Artifacts { get; private set; } = [];
    public PluginEntry[] Plugins { get; private set; } = [];
    public Operation[] Operations { get; private set; } = [];
    public UserAccount[] Accounts { get; private set; } = [];
    public PluginListing[] Catalog { get; private set; } = [];
    public ChannelRecord Published { get; private set; } = null!;
    public string? DialogError { get; private set; }
    public PluginEntry? PluginDraft { get; private set; }
    public (string Name, string Role)? AccountDraft { get; private set; }
    public PluginEntry? Editable => Plugins.SingleOrDefault(item => item.Id == Edit);
    public PluginEntry? SelectedPlugin => Plugins.SingleOrDefault(item => item.Id == Plugin);
    public UserAccount? EditableAccount => Accounts.SingleOrDefault(item => item.Name == Edit);
    public string ChannelLabel => Channel == "preview" ? "预览渠道" : "稳定渠道";
    public IEnumerable<PluginEntry> MatchingPlugins => string.IsNullOrWhiteSpace(Q) ? Plugins :
        Plugins.Where(item => item.Name.Contains(Q, StringComparison.OrdinalIgnoreCase) ||
                              item.Id.Contains(Q, StringComparison.OrdinalIgnoreCase));
    public string? DialogCloseUrl => Url.Page("/Index", new { tab = Tab, channel = Channel, plugin = Tab == "versions" ? Plugin : null, q = Q });

    public IActionResult OnGet()
    {
        Normalize();
        if (Tab == "users" && !Admin)
            return Forbid();
        Published = store.GetChannel(Channel);
        switch (Tab)
        {
            case "tool":
                Artifacts = store.Artifacts().Where(item => item.Kind == "tool").ToArray();
                break;
            case "versions":
                Plugins = store.Plugins();
                Artifacts = store.Artifacts().Where(item => item.Kind == "plugin" &&
                    (string.IsNullOrEmpty(Plugin) || item.Id == Plugin)).ToArray();
                break;
            case "catalog":
                Plugins = store.Plugins();
                if (Dialog == "preview")
                    Catalog = store.Preview(Channel).Plugins.Where(plugin => plugin.Versions.Length > 0).ToArray();
                if (Dialog == "plugin" && Edit != null && Editable == null)
                    return NotFound();
                break;
            case "history":
                Operations = store.History(UtcDay(From), UtcDay(Through, end: true), Author,
                    PublishedChannel is "stable" or "preview" ? PublishedChannel : null,
                    Outcome is "ok" or "error" ? Outcome : null);
                break;
            case "users":
                Accounts = store.Users().ToArray();
                if (Dialog == "account" && Edit != null && EditableAccount == null)
                    return NotFound();
                break;
        }
        return Page();
    }

    public IActionResult OnPost(string operation, string? id, string? version, string? action, string? name,
        string? description, string? category, int order, bool visible, string? role, string? password,
        IFormFile? bundle, IFormFile? manifest, IFormFile? icon)
    {
        Normalize();
        var author = User.Identity?.Name ?? throw new InvalidOperationException("会话无效。");
        if (!Admin && operation is ("tool-publish" or "plugin-publish" or "refresh" or "user-save"))
            return Forbid();

        var target = string.Join("/", new[] { Channel, id, version }.Where(part => !string.IsNullOrEmpty(part)));
        var message = "操作完成。";
        try
        {
            switch (operation)
            {
                case "tool-import":
                    using (var input = Required(bundle, "工具发布包 ZIP").OpenReadStream())
                        store.ImportTool(input);
                    target = bundle!.FileName;
                    message = "工具版本校验通过，可在版本列表中发布。";
                    break;
                case "plugin-import":
                    if (string.IsNullOrEmpty(id) || !store.Plugins().Any(item => item.Id == id))
                        throw new InvalidDataException("请选择一个已有目录条目的插件。");
                    Plugin = id;
                    using (var signed = Required(manifest, "签名清单").OpenReadStream())
                    using (var input = Required(bundle, "插件 ZIP").OpenReadStream())
                        store.ImportPlugin(signed, manifest!.Length, input, id);
                    message = $"插件版本校验通过，可在列表中发布到{ChannelLabel}。";
                    break;
                case "listing":
                    if (Edit != null && Edit != id)
                        throw new InvalidDataException("编辑时无法修改插件 ID。");
                    using (var image = icon?.OpenReadStream())
                        store.SavePlugin(new(id ?? "", name ?? "", description ?? "", category ?? "", order, visible),
                            image, icon?.Length ?? 0, create: Edit == null);
                    message = "目录草稿已保存。";
                    break;
                case "tool-publish":
                    store.SetTool(Channel, action ?? "", version ?? "");
                    break;
                case "plugin-publish":
                    store.SetPlugin(Channel, action ?? "", id ?? "", version ?? "");
                    break;
                case "refresh":
                    store.Republish(Channel);
                    message = $"目录已发布到{ChannelLabel}。";
                    break;
                case "user-save":
                    if (Edit != null && Edit != id)
                        throw new InvalidDataException("编辑时无法修改账号名。");
                    store.SaveUser(id ?? "", role ?? "", password ?? "", create: Edit == null);
                    message = "账号已保存。";
                    break;
                default:
                    return BadRequest();
            }
            store.Log(author, operation + (action == null ? "" : "/" + action), target, "成功");
            Notice = message;
            Failed = false;
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or InvalidOperationException or ArgumentException
                                   or UnauthorizedAccessException or System.Text.Json.JsonException or System.Security.Cryptography.CryptographicException)
        {
            log.LogWarning(ex, "发布操作 {Operation} 处理失败。", operation);
            message = ex is UnauthorizedAccessException ? "服务没有足够的文件权限。" : ex.Message;
            store.Log(author, operation, target, "失败 · " + message);
            var dialog = operation switch
            {
                "listing" => "plugin",
                "tool-import" or "plugin-import" => "upload",
                "user-save" => "account",
                _ => null
            };
            if (dialog != null)
            {
                Dialog = dialog;
                DialogError = message;
                if (operation == "plugin-import")
                    Plugin = id;
                if (operation == "listing")
                    PluginDraft = new(Clipped(id, 64), Clipped(name, 80), Clipped(description, 500),
                        Clipped(category, 40), order, visible);
                if (operation == "user-save")
                    AccountDraft = (Clipped(id, 64), role == "admin" ? "admin" : "maintainer");
                return OnGet();
            }
            Notice = message;
            Failed = true;
        }
        if (operation == "plugin-import")
            return RedirectToPage(new { tab = "versions", channel = Channel, plugin = Plugin });
        return RedirectToPage(new { tab = Tab, channel = Channel, plugin = Plugin, q = Q });
    }

    public string? LatestPluginVersion(string id) =>
        Published.State.Plugins.TryGetValue(id, out var entry)
            ? entry.Versions.OrderByDescending(ReleaseIO.Version).FirstOrDefault()
            : null;

    public bool Live(Artifact artifact) => artifact.Kind == "tool" ? Published.State.Tool == artifact.Version :
        Published.State.Plugins.TryGetValue(artifact.Id, out var entry) && entry.Versions.Contains(artifact.Version);

    public bool CanPublish(Artifact artifact) => !Live(artifact) &&
        (artifact.Kind != "tool" || Published.State.Tool is not { } current ||
         ReleaseIO.Version(artifact.Version) > ReleaseIO.Version(current));

    public bool CanRollback(Artifact artifact)
    {
        var target = ReleaseIO.Version(artifact.Version);
        if (artifact.Kind == "tool")
            return Published.State.Tool is { } current && ReleaseIO.Version(current) > target;

        return Published.State.Plugins.TryGetValue(artifact.Id, out var entry) &&
            entry.Versions.Any(version => ReleaseIO.Version(version) > target);
    }

    public static string Size(long bytes) => bytes switch
    {
        >= 1048576 => $"{bytes / 1048576d:0.##} MiB",
        >= 1024 => $"{bytes / 1024d:0.##} KiB",
        _ => $"{bytes} B"
    };

    public static string AuditLabel(string action) => action switch
    {
        "tool-import" => "上传工具版本",
        "plugin-import" => "上传插件版本",
        "listing" => "保存目录草稿",
        "refresh" => "发布插件目录",
        "user-save" => "保存账号",
        "tool-publish" => "工具版本发布操作",
        "plugin-publish" => "插件版本发布操作",
        "tool-publish/publish" or "工具版本/publish" => "发布工具版本",
        "tool-publish/withdraw" or "工具版本/withdraw" => "撤回工具版本",
        "tool-publish/rollback" or "工具版本/rollback" => "回退工具版本",
        "plugin-publish/publish" => "发布插件版本",
        "plugin-publish/withdraw" => "撤回插件版本",
        "plugin-publish/rollback" => "回退插件版本",
        _ => action
    };

    private static string? UtcDay(DateOnly? day, bool end = false) => day is { } date && date.Year is > 1 and < 9999
        ? new DateTimeOffset(date.AddDays(end ? 1 : 0).ToDateTime(TimeOnly.MinValue), TimeSpan.FromHours(8))
            .ToUniversalTime().ToString("O")
        : null;

    private void Normalize()
    {
        Tab = Tab is "catalog" or "versions" or "history" or "users" ? Tab : "tool";
        Channel = Channel == "preview" ? "preview" : "stable";
        Dialog = (Tab, Dialog) switch
        {
            ("catalog", "plugin" or "preview" or "upload") or ("tool" or "versions", "upload") or ("users", "account") => Dialog,
            ("catalog", null) when !string.IsNullOrEmpty(Edit) => "plugin",
            _ => null
        };
        Edit = Dialog is ("plugin" or "account") && Edit?.Length is > 0 and <= 64 ? Edit : null;
        Plugin = (Tab == "versions" || (Tab, Dialog) == ("catalog", "upload")) &&
            Plugin?.Length is > 0 and <= 64 ? Plugin : null;
        Q = Tab == "catalog" ? Clipped(Q?.Trim(), 80) : null;
    }

    private static string Clipped(string? value, int limit) =>
        value == null ? "" : value[..Math.Min(value.Length, limit)];

    private static IFormFile Required(IFormFile? file, string label) => file is { Length: > 0 } ? file :
        throw new InvalidDataException($"请选择{label}。");
}
