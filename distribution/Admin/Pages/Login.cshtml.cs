using System.Security.Claims;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.Mvc.RazorPages;
using Microsoft.AspNetCore.RateLimiting;

namespace DeskTools.Admin;

[AllowAnonymous]
[EnableRateLimiting("login")]
public sealed class LoginModel(ReleaseStore store) : PageModel
{
    public string? Error { get; private set; }
    public string SubmittedUser { get; private set; } = "";

    public IActionResult OnGet() =>
        User.Identity?.IsAuthenticated == true ? RedirectToPage("/Index") : Page();

    public async Task<IActionResult> OnPost(string user, string password)
    {
        if (string.IsNullOrEmpty(user) || user.Length > 64 || string.IsNullOrEmpty(password) || password.Length > 128)
        {
            Error = "请输入有效的账号和密码。";
            return Page();
        }
        SubmittedUser = user;
        var account = store.Authenticate(user, password);
        if (account == null)
        {
            Error = "账号或密码错误。";
            return Page();
        }
        var scheme = CookieAuthenticationDefaults.AuthenticationScheme;
        var identity = new ClaimsIdentity([new(ClaimTypes.Name, account.Name), new(ClaimTypes.Role, account.Role),
            new("account-version", AccountVersion.For(account))], scheme);
        await HttpContext.SignInAsync(scheme, new ClaimsPrincipal(identity));
        return RedirectToPage("/Index");
    }

    public async Task<IActionResult> OnPostLogout()
    {
        await HttpContext.SignOutAsync();
        return RedirectToPage("/Login");
    }
}
