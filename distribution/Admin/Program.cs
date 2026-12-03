using System.Threading.RateLimiting;
using DeskTools.Admin;
using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.AspNetCore.Http.Features;
using Microsoft.AspNetCore.HttpOverrides;

var builder = WebApplication.CreateBuilder(args.Length > 0 && args[0] == "operator" ? [] : args);
var store = new ReleaseStore(builder.Configuration);
if (args is ["operator", .. var command])
{
    switch (command)
    {
        case ["bootstrap", var user, var passwordFile] when !store.Users().Any():
            store.SaveUser(user, "admin", File.ReadAllText(passwordFile).TrimEnd('\r', '\n'));
            store.Log(user, "初始化管理员", user, "成功");
            break;
        case ["tool", var bundle]:
            using (var input = File.OpenRead(bundle))
                store.ImportTool(input);
            store.Log("operator", "导入工具版本", Path.GetFileName(bundle), "成功");
            break;
        case ["plugin", var manifest, var package]:
            using (var metadata = File.OpenRead(manifest))
            using (var input = File.OpenRead(package))
                store.ImportPlugin(metadata, metadata.Length, input);
            store.Log("operator", "导入插件版本", Path.GetFileName(Path.GetDirectoryName(manifest))!, "成功");
            break;
        case ["listing", var id, var name, var description, var category]:
            store.SavePlugin(new(id, name, description, category, 0, true), null);
            store.Log("operator", "创建目录条目", id, "成功");
            break;
        case ["publish-tool", var channel, var version]:
            store.SetTool(channel, "publish", version);
            store.Log("operator", "发布工具", channel + "/" + version, "成功");
            break;
        case ["publish-plugin", var channel, var id, var version]:
            store.SetPlugin(channel, "publish", id, version);
            store.Log("operator", "发布插件", channel + "/" + id + "/" + version, "成功");
            break;
        case ["tool-state", var channel, var action, var version]:
            store.SetTool(channel, action, version);
            store.Log("operator", "工具版本/" + action, channel + "/" + version, "成功");
            break;
        case ["backup", var path]:
            store.Backup(path);
            break;
        case ["refresh"]:
            store.RenewDue();
            break;
        default:
            throw new InvalidOperationException("命令无效，或管理员已初始化。");
    }
    return;
}

var basePath = builder.Configuration["Release:PathBase"] ?? "";
var development = builder.Environment.IsDevelopment();
builder.Services.AddSingleton(store);
builder.Services.AddHostedService<CatalogRenewal>();
builder.Services.AddAuthorization();
builder.Services.AddAuthentication(CookieAuthenticationDefaults.AuthenticationScheme).AddCookie(options =>
{
    options.LoginPath = "/Login";
    options.ExpireTimeSpan = TimeSpan.FromHours(8);
    options.Cookie.Name = "DeskTools.Admin";
    options.Cookie.HttpOnly = true;
    options.Cookie.SameSite = SameSiteMode.Strict;
    options.Cookie.SecurePolicy = development ? CookieSecurePolicy.SameAsRequest : CookieSecurePolicy.Always;
    options.Events.OnRedirectToLogin = context =>
    {
        if (context.Request.Path.StartsWithSegments("/api"))
            context.Response.StatusCode = StatusCodes.Status401Unauthorized;
        else
            context.Response.Redirect(context.RedirectUri);
        return Task.CompletedTask;
    };
    options.Events.OnRedirectToAccessDenied = context =>
    {
        context.Response.StatusCode = StatusCodes.Status403Forbidden;
        return Task.CompletedTask;
    };
    options.Events.OnValidatePrincipal = context =>
    {
        var account = store.Users().SingleOrDefault(user => user.Name == context.Principal?.Identity?.Name);
        var session = context.Principal?.FindFirst("account-version")?.Value;
        if (account == null || session != AccountVersion.For(account))
            context.RejectPrincipal();
        return Task.CompletedTask;
    };
});
builder.Services.AddAntiforgery(options =>
{
    options.HeaderName = AdminApi.CsrfHeader;
    options.Cookie.Name = "DeskTools.Csrf";
    options.Cookie.SameSite = SameSiteMode.Strict;
    options.Cookie.SecurePolicy = development ? CookieSecurePolicy.SameAsRequest : CookieSecurePolicy.Always;
});
var keyFolder = Directory.CreateDirectory(Path.Combine(store.PrivateRoot, "web-keys"));
builder.Services.AddDataProtection().SetApplicationName("DeskTools.Admin").PersistKeysToFileSystem(keyFolder);
builder.Services.Configure<FormOptions>(options => options.MultipartBodyLengthLimit = 1024L * 1024 * 1024);
builder.WebHost.ConfigureKestrel(options => options.Limits.MaxRequestBodySize = 1024L * 1024 * 1024);
builder.Services.Configure<ForwardedHeadersOptions>(options =>
    options.ForwardedHeaders = ForwardedHeaders.XForwardedFor | ForwardedHeaders.XForwardedProto);
builder.Services.AddRateLimiter(options =>
{
    options.RejectionStatusCode = StatusCodes.Status429TooManyRequests;
    options.AddPolicy("login", context => RateLimitPartition.GetFixedWindowLimiter(
        context.Connection.RemoteIpAddress?.ToString() ?? "unknown",
        _ => new FixedWindowRateLimiterOptions { PermitLimit = 12, Window = TimeSpan.FromMinutes(5) }));
});

var app = builder.Build();
app.UseForwardedHeaders();
if (!string.IsNullOrEmpty(basePath))
{
    app.UsePathBase(basePath);
    app.Use(async (context, next) =>
    {
        if (context.Request.PathBase != new PathString(basePath))
        {
            context.Response.StatusCode = 404;
            return;
        }
        await next(context);
    });
}
app.Use(async (context, next) =>
{
    context.Response.Headers.ContentSecurityPolicy = "default-src 'self'; img-src 'self' blob:; frame-ancestors 'none'; form-action 'self'; base-uri 'none'";
    context.Response.Headers.XContentTypeOptions = "nosniff";
    context.Response.Headers.CacheControl = "no-store";
    context.Response.Headers["Referrer-Policy"] = "same-origin";
    await next(context);
});
if (!app.Environment.IsDevelopment())
    app.UseExceptionHandler(exception => exception.Run(context =>
        Results.Problem(statusCode: 500, title: "后台暂时无法处理请求。").ExecuteAsync(context)));
app.UseStaticFiles(new StaticFileOptions
{
    OnPrepareResponse = context =>
    {
        if (context.Context.Request.Path.StartsWithSegments("/ui/assets"))
            context.Context.Response.Headers.CacheControl = "public, max-age=31536000, immutable";
    }
});
app.UseRouting();
app.UseRateLimiter();
app.UseAuthentication();
app.UseAuthorization();
var entry = File.ReadAllText(Path.Combine(app.Environment.WebRootPath, "ui", "index.html"));
var shell = entry.Replace("./assets/", new PathString(basePath).ToUriComponent() + "/ui/assets/");
IResult AdminShell() => Results.Content(shell, "text/html; charset=utf-8");
app.MapGet("/Login", AdminShell);
app.MapGet("/", AdminShell).RequireAuthorization();
app.MapGet("/workspace", AdminShell).RequireAuthorization();
app.MapGet("/Index", AdminShell).RequireAuthorization();
app.MapAdminApi();
app.Run();

internal sealed class CatalogRenewal(ReleaseStore store, ILogger<CatalogRenewal> log) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        using var timer = new PeriodicTimer(TimeSpan.FromHours(4));
        do
        {
            try { store.RenewDue(); }
            catch (Exception ex) { log.LogError(ex, "无法更新发布目录。"); }
        }
        while (await timer.WaitForNextTickAsync(stoppingToken));
    }
}

public static class AccountVersion
{
    public static string For(UserAccount account) => Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(
        System.Text.Encoding.UTF8.GetBytes(account.Role + ":" + account.Hash)));
}
