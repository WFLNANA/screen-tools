using DeskTools.Releases;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.Mvc.RazorPages;

namespace DeskTools.Admin;

public sealed class IndexModel(ReleaseStore store, ILogger<IndexModel> log) : PageModel
{
    [BindProperty(SupportsGet = true)] public string Tab { get; set; } = "tool";
    [BindProperty(SupportsGet = true)] public string Channel { get; set; } = "stable";
    [BindProperty(SupportsGet = true)] public string? Edit { get; set; }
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
    public PluginEntry? Editable => Plugins.SingleOrDefault(x => x.Id == Edit);

    public IActionResult OnGet()
    {
        Normalize();
        if (Tab == "users" && !Admin)
            return Forbid();
        Published = store.GetChannel(Channel);
        switch (Tab)
        {
            case "tool":
            case "versions":
                var toolVersions = Tab == "tool";
                Artifacts = store.Artifacts().Where(a => a.Kind == (toolVersions ? "tool" : "plugin")).ToArray();
                if (!toolVersions)
                    Plugins = store.Plugins();
                break;
            case "catalog":
                Plugins = store.Plugins();
                Catalog = store.Preview(Channel).Plugins.Where(plugin => plugin.Versions.Length > 0).ToArray();
                break;
            case "history":
                Operations = store.History(UtcDay(From), UtcDay(Through, end: true), Author,
                    PublishedChannel is "stable" or "preview" ? PublishedChannel : null,
                    Outcome is "ok" or "error" ? Outcome : null);
                break;
            case "users":
                Accounts = store.Users().ToArray();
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
        var adminOnly = operation is "tool-publish" or "plugin-publish" or "refresh" or "user-save";
        if (adminOnly && !Admin)
            return Forbid();
        string target = string.Join("/", new[] { Channel, id, version }.Where(part => !string.IsNullOrEmpty(part)));
        try
        {
            switch (operation)
            {
                case "tool-import":
                    using (var input = Required(bundle).OpenReadStream())
                        store.ImportTool(input);
                    target = bundle!.FileName;
                    break;
                case "plugin-import":
                    using (var signed = Required(manifest).OpenReadStream())
                    using (var input = Required(bundle).OpenReadStream())
                        store.ImportPlugin(signed, manifest!.Length, input);
                    target = bundle!.FileName;
                    break;
                case "listing":
                    using (var image = icon?.OpenReadStream())
                        store.SavePlugin(new(id ?? "", name ?? "", description ?? "", category ?? "", order, visible),
                            image, icon?.Length ?? 0);
                    break;
                case "tool-publish":
                    store.SetTool(Channel, action ?? "", version ?? "");
                    break;
                case "plugin-publish":
                    store.SetPlugin(Channel, action ?? "", id ?? "", version ?? "");
                    break;
                case "refresh":
                    store.Republish(Channel);
                    break;
                case "user-save":
                    store.SaveUser(id ?? "", role ?? "", password ?? "");
                    break;
                default:
                    return BadRequest();
            }
            store.Log(author, operation + (action == null ? "" : "/" + action), target, "成功");
            Notice = operation == "listing" ? "目录草稿已保存，由管理员发布到所选渠道后生效。" : "操作完成。";
            Failed = false;
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or InvalidOperationException or ArgumentException
                                      or System.Text.Json.JsonException or System.Security.Cryptography.CryptographicException)
        {
            log.LogWarning(ex, "发布操作 {Operation} 处理失败。", operation);
            Notice = ex is UnauthorizedAccessException ? "服务没有足够的文件权限。" : ex.Message;
            Failed = true;
            store.Log(author, operation, target, "失败 · " + Notice);
        }
        return RedirectToPage(new { tab = Tab, channel = Channel, edit = Edit });
    }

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
    }

    private static IFormFile Required(IFormFile? file) => file is { Length: > 0 } ? file :
        throw new InvalidDataException("请选择需要上传的文件。");
}
