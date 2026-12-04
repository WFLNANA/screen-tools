using System.Globalization;
using System.Security.Claims;
using DeskTools.Releases;
using Microsoft.AspNetCore.Antiforgery;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authentication.Cookies;

namespace DeskTools.Admin;

internal static class AdminApi
{
    public const string CsrfHeader = "X-DeskTools-CSRF";

    public static void MapAdminApi(this WebApplication app)
    {
        var api = app.MapGroup("/api");
        api.MapGet("/session", (HttpContext context, IAntiforgery antiforgery) =>
            Results.Ok(new { user = context.User.Identity?.Name, admin = context.User.IsInRole("admin"),
                csrf = antiforgery.GetAndStoreTokens(context).RequestToken }));
        api.MapPost("/login", Login).RequireRateLimiting("login");

        var secured = api.MapGroup("").RequireAuthorization();
        secured.MapPost("/logout", Logout);
        secured.MapGet("/workspace", Workspace);
        secured.MapGet("/plugins/{id}/icon", (ReleaseStore store, string id) =>
            store.PluginIconPath(id) is { } path ? Results.File(path, "image/png") : Results.NotFound());
        secured.MapGet("/catalog-preview", (ReleaseStore store, string? channel) => Results.Ok(
            store.Preview(Channel(channel)).Plugins.Where(item => item.Versions.Length > 0)
                .Select(item => new { item.Id, item.Name, item.Description,
                    item.LaunchMode, item.UsageHint,
                    versions = item.Versions.Select(version => version.Version) })));
        secured.MapPost("/operations/{operation}", Operate);
    }

    private static async Task<IResult> Login(HttpContext context, IAntiforgery antiforgery, ReleaseStore store)
    {
        if (!await ValidForm(context, antiforgery))
            return Error(400, "表单校验失败，请刷新页面后重试。");
        var form = await context.Request.ReadFormAsync();
        var user = Field(form, "user");
        var password = Field(form, "password");
        if (user.Length is 0 or > 64 || password.Length is 0 or > 128)
            return Error(400, "请输入有效的账号和密码。");
        var account = store.Authenticate(user, password);
        if (account == null)
            return Error(400, "账号或密码错误。");
        var scheme = CookieAuthenticationDefaults.AuthenticationScheme;
        var identity = new ClaimsIdentity([new(ClaimTypes.Name, account.Name), new(ClaimTypes.Role, account.Role),
            new("account-version", AccountVersion.For(account))], scheme);
        await context.SignInAsync(scheme, new ClaimsPrincipal(identity));
        return Results.NoContent();
    }

    private static async Task<IResult> Logout(HttpContext context, IAntiforgery antiforgery)
    {
        if (!await ValidForm(context, antiforgery))
            return Error(400, "表单校验失败，请刷新页面后重试。");
        await context.SignOutAsync();
        return Results.NoContent();
    }

    private static IResult Workspace(HttpContext context, ReleaseStore store, string? tab, string? channel,
        string? plugin, string? from, string? through, string? author, string? publishedChannel, string? outcome)
    {
        var scope = Channel(channel);
        switch (tab)
        {
            case "users":
                return context.User.IsInRole("admin")
                    ? Results.Ok(new { accounts = store.Users().Select(user => new { user.Name, user.Role }) })
                    : Error(403, "当前账号没有管理账号的权限。");
            case "history":
                return Results.Ok(new { operations = store.History(UtcDay(from), UtcDay(through, end: true), author,
                    publishedChannel is "stable" or "preview" ? publishedChannel : null,
                    outcome is "ok" or "error" ? outcome : null).Select(entry => new
                    { entry.Time, entry.User, action = AuditLabel(entry.Action), entry.Target, entry.Result }) });
            case "catalog":
            case "versions":
                var plugins = store.Plugins();
                var state = store.GetChannel(scope).State;
                var listings = plugins.Select(item => new { item.Id, item.Name, item.Description, item.Category,
                    item.Order, item.Visible, hasIcon = item.Icon != null, item.IconColor, item.IconBackgroundColor,
                    launchMode = PluginUsage.Mode(item.Id, item.LaunchMode),
                    usageHint = PluginUsage.Hint(item.Id, item.UsageHint),
                    latestVersion = state.Plugins.GetValueOrDefault(item.Id)?.Versions.MaxBy(ReleaseIO.Version) });
                if (tab == "catalog")
                    return Results.Ok(new { plugins = listings });
                var versions = store.Artifacts().Where(item => item.Kind == "plugin" &&
                    (string.IsNullOrEmpty(plugin) || item.Id == plugin));
                return Results.Ok(new { plugins = listings, artifacts = versions.Select(item => VersionRow(item, state)) });
            default:
                var tools = store.GetChannel(scope).State;
                return Results.Ok(new { currentTool = tools.Tool, artifacts = store.Artifacts()
                    .Where(item => item.Kind == "tool").Select(item => VersionRow(item, tools)) });
        }
    }

    private static object VersionRow(Artifact artifact, ChannelState state)
    {
        var tool = artifact.Kind == "tool";
        string[] published = tool ? state.Tool is { } current ? [current] : [] :
            state.Plugins.GetValueOrDefault(artifact.Id)?.Versions ?? [];
        var live = published.Contains(artifact.Version);
        var newerIsLive = published.Any(version => ReleaseIO.Version(version) > ReleaseIO.Version(artifact.Version));
        return new { artifact.Id, artifact.Version, artifact.Size, artifact.Detail, artifact.MinHost, artifact.MaxHost,
            live, canPublish = !live && (!tool || !newerIsLive), canRollback = newerIsLive };
    }

    private static async Task<IResult> Operate(HttpContext context, IAntiforgery antiforgery, ReleaseStore store,
        ILoggerFactory logging, string operation, string? channel)
    {
        if (operation is not ("tool-import" or "plugin-import" or "listing" or "tool-publish" or
                              "plugin-publish" or "refresh" or "user-save"))
            return Error(404, "找不到该操作。");
        if (operation is ("tool-publish" or "plugin-publish" or "refresh" or "user-save") && !context.User.IsInRole("admin"))
            return Error(403, "当前账号没有执行此操作的权限。");
        if (!await ValidForm(context, antiforgery))
            return Error(400, "表单校验失败，请刷新页面后重试。");

        var author = context.User.Identity!.Name!;
        var scope = Channel(channel);
        var label = scope == "preview" ? "预览渠道" : "稳定渠道";
        var target = scope;
        var message = "操作完成。";
        try
        {
            var form = await context.Request.ReadFormAsync(context.RequestAborted);
            var id = Field(form, "id");
            var version = Field(form, "version");
            var action = Field(form, "action");
            target = string.Join('/', new[] { scope, id, version }.Where(part => part.Length > 0));
            var edit = Field(form, "edit");
            switch (operation)
            {
                case "tool-import":
                    var tool = Required(form, "bundle", "工具发布包 ZIP");
                    using (var input = tool.OpenReadStream())
                        store.ImportTool(input);
                    target = Path.GetFileName(tool.FileName);
                    message = "工具版本校验通过，可在版本列表中发布。";
                    break;
                case "plugin-import":
                    if (!store.Plugins().Any(item => item.Id == id))
                        throw new InvalidDataException("请选择一个已有目录条目的插件。");
                    var manifest = Required(form, "manifest", "签名清单");
                    using (var signed = manifest.OpenReadStream())
                    using (var input = Required(form, "bundle", "插件 ZIP").OpenReadStream())
                        store.ImportPlugin(signed, manifest.Length, input, id);
                    message = $"插件版本校验通过，可在列表中发布到{label}。";
                    break;
                case "listing":
                    if (edit.Length > 0 && edit != id)
                        throw new InvalidDataException("编辑时无法修改插件 ID。");
                    if (!int.TryParse(Field(form, "order"), NumberStyles.Integer, CultureInfo.InvariantCulture, out var order))
                        throw new InvalidDataException("请输入有效的排序值。");
                    var icon = form.Files.GetFile("icon");
                    using (var image = icon?.OpenReadStream())
                        store.SavePlugin(new(id, Field(form, "name"), Field(form, "description"), Field(form, "category"),
                            order, Field(form, "visible") == "true",
                            IconColor: form.ContainsKey("iconColor") ? Field(form, "iconColor") : null,
                            IconBackgroundColor: form.ContainsKey("iconBackgroundColor") ? Field(form, "iconBackgroundColor") : null,
                            LaunchMode: form.ContainsKey("launchMode") ? Field(form, "launchMode") : null,
                            UsageHint: form.ContainsKey("usageHint") ? Field(form, "usageHint") : null),
                            image, icon?.Length ?? 0, create: edit.Length == 0);
                    message = "目录草稿已保存。";
                    break;
                case "tool-publish":
                    store.SetTool(scope, action, version);
                    break;
                case "plugin-publish":
                    store.SetPlugin(scope, action, id, version);
                    break;
                case "refresh":
                    store.Republish(scope);
                    message = $"目录已发布到{label}。";
                    break;
                case "user-save":
                    if (edit.Length > 0 && edit != id)
                        throw new InvalidDataException("编辑时无法修改账号名。");
                    store.SaveUser(id, Field(form, "role"), Field(form, "password"), create: edit.Length == 0);
                    message = id == author ? "账号已保存，请使用新密码重新登录。" : "账号已保存。";
                    break;
            }
            store.Log(author, action.Length == 0 ? operation : $"{operation}/{action}", target, "成功");
            return Results.Ok(new { message });
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or InvalidOperationException or ArgumentException
                                   or UnauthorizedAccessException or System.Text.Json.JsonException or System.Security.Cryptography.CryptographicException)
        {
            logging.CreateLogger("AdminOperations").LogWarning(ex, "发布操作 {Operation} 处理失败。", operation);
            message = ex is UnauthorizedAccessException ? "服务没有足够的文件权限。" : ex.Message;
            store.Log(author, operation, target, "失败 · " + message);
            return Error(400, message);
        }
    }

    private static async Task<bool> ValidForm(HttpContext context, IAntiforgery antiforgery) =>
        context.Request.HasFormContentType && context.Request.Headers.ContainsKey(CsrfHeader) &&
        await antiforgery.IsRequestValidAsync(context);

    private static IResult Error(int status, string message) => Results.Json(new { message }, statusCode: status);

    private static string Field(IFormCollection form, string name) => form[name].ToString();

    private static IFormFile Required(IFormCollection form, string name, string label) =>
        form.Files.GetFile(name) is { Length: > 0 } file ? file : throw new InvalidDataException($"请选择{label}。");

    private static string Channel(string? value) => value == "preview" ? "preview" : "stable";

    private static string? UtcDay(string? value, bool end = false) =>
        DateOnly.TryParseExact(value, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out var date) &&
        date.Year is > 1 and < 9999
            ? new DateTimeOffset(date.AddDays(end ? 1 : 0).ToDateTime(TimeOnly.MinValue), TimeSpan.FromHours(8))
                .ToUniversalTime().ToString("O")
            : null;

    private static string AuditLabel(string action) => action switch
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
}
