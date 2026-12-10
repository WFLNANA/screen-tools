#include "memowindows.h"

#include <QByteArray>
#include <QtCore/qscopeguard.h>
#include <array>
#include <cstring>
#include <cwchar>

#include <windows.h>
#include <wincred.h>
#define SECURITY_WIN32
#include <security.h>
#include <secext.h>
#include <userconsentverifierinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Security.Credentials.UI.h>

namespace Memo
{
namespace
{
QByteArray tokenIdentity(HANDLE token)
{
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    if (!size)
        return {};
    QByteArray buffer(size, Qt::Uninitialized);
    if (!GetTokenInformation(token, TokenUser, buffer.data(), size, &size))
        return {};
    return buffer;
}

bool currentWindowsUser(HANDLE candidate)
{
    HANDLE current = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &current))
        return false;
    const auto closeCurrent = qScopeGuard([&] { CloseHandle(current); });
    const auto currentInfo = tokenIdentity(current);
    const auto candidateInfo = tokenIdentity(candidate);
    if (currentInfo.isEmpty() || candidateInfo.isEmpty())
        return false;
    return EqualSid(reinterpret_cast<const TOKEN_USER *>(currentInfo.constData())->User.Sid,
                    reinterpret_cast<const TOKEN_USER *>(candidateInfo.constData())->User.Sid);
}

HGLOBAL clipboardBuffer(const void *data, SIZE_T bytes)
{
    const auto buffer = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!buffer)
        return nullptr;
    auto *memory = GlobalLock(buffer);
    if (!memory)
    {
        GlobalFree(buffer);
        return nullptr;
    }
    std::memcpy(memory, data, bytes);
    GlobalUnlock(buffer);
    return buffer;
}
}

Verification verifyWindowsHello(WId owner)
{
    using namespace winrt::Windows::Security::Credentials::UI;
    using VerificationOperation = winrt::Windows::Foundation::IAsyncOperation<UserConsentVerificationResult>;
    try
    {
        winrt::init_apartment();
        const auto leaveApartment = qScopeGuard([] { winrt::uninit_apartment(); });
        const auto interop = winrt::get_activation_factory<UserConsentVerifier, IUserConsentVerifierInterop>();
        if (UserConsentVerifier::CheckAvailabilityAsync().get() != UserConsentVerifierAvailability::Available)
            return Verification::Unavailable;
        const winrt::hstring message(L"验证 Windows 身份以解锁简助手备忘录");
        const auto result = winrt::capture<VerificationOperation>(
            interop, &IUserConsentVerifierInterop::RequestVerificationForWindowAsync, reinterpret_cast<HWND>(owner),
            static_cast<HSTRING>(winrt::get_abi(message))).get();
        switch (result)
        {
        case UserConsentVerificationResult::Verified: return Verification::Verified;
        case UserConsentVerificationResult::Canceled: return Verification::Cancelled;
        case UserConsentVerificationResult::RetriesExhausted: return Verification::Rejected;
        default: return Verification::Unavailable;
        }
    }
    catch (const winrt::hresult_canceled &)
    {
        return Verification::Cancelled;
    }
    catch (const winrt::hresult_error &)
    {
        return Verification::Unavailable;
    }
}

Verification verifyWindowsPassword(WId owner)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return Verification::Unavailable;
    const auto leaveApartment = qScopeGuard([] { CoUninitialize(); });
    CREDUI_INFOW info{sizeof(CREDUI_INFOW), reinterpret_cast<HWND>(owner),
                     L"请输入当前已登录 Windows 账户的密码。", L"解锁简助手备忘录", nullptr};
    ULONG package = 0;
    void *credentials = nullptr;
    ULONG credentialBytes = 0;
    std::array<wchar_t, CREDUI_MAX_USERNAME_LENGTH + 1> account{};
    ULONG accountSize = ULONG(account.size());
    std::array<BYTE, 4096> input{};
    DWORD inputSize = DWORD(input.size());
    wchar_t emptyPassword[] = L"";
    if (!GetUserNameExW(NameSamCompatible, account.data(), &accountSize) ||
        !CredPackAuthenticationBufferW(0, account.data(), emptyPassword, input.data(), &inputSize))
        inputSize = 0;
    const DWORD result = CredUIPromptForWindowsCredentialsW(&info, 0, &package,
        inputSize ? input.data() : nullptr, inputSize, &credentials, &credentialBytes, nullptr, CREDUIWIN_GENERIC);
    const auto freeCredentials = qScopeGuard([&] {
        if (credentials)
        {
            SecureZeroMemory(credentials, credentialBytes);
            CoTaskMemFree(credentials);
        }
    });
    if (result == ERROR_CANCELLED)
        return Verification::Cancelled;
    if (result != ERROR_SUCCESS || !credentials)
        return Verification::Unavailable;

    std::array<wchar_t, CREDUI_MAX_USERNAME_LENGTH + 1> user{}, domain{};
    std::array<wchar_t, CREDUI_MAX_PASSWORD_LENGTH + 1> password{};
    const auto erasePassword = qScopeGuard([&] { SecureZeroMemory(password.data(), sizeof password); });
    DWORD userSize = DWORD(user.size()), domainSize = DWORD(domain.size()), passwordSize = DWORD(password.size());
    if (!CredUnPackAuthenticationBufferW(0, credentials, credentialBytes,
            user.data(), &userSize, domain.data(), &domainSize, password.data(), &passwordSize) ||
        !user.front() || !password.front())
        return Verification::Rejected;

    wchar_t *username = user.data();
    const wchar_t *authority = domain.front() ? domain.data() : L".";
    if (auto *separator = std::wcschr(username, L'\\'))
    {
        *separator = L'\0';
        authority = username;
        username = separator + 1;
    }
    else if (std::wcschr(username, L'@') && !domain.front())
        authority = nullptr;

    HANDLE token = nullptr;
    if (!LogonUserW(username, authority, password.data(), LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &token))
        return Verification::Rejected;
    const auto closeToken = qScopeGuard([&] { CloseHandle(token); });
    return currentWindowsUser(token) ? Verification::Verified : Verification::Rejected;
}

quint32 copyPrivateText(WId owner, const QString &text)
{
    const auto exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (!exclude || !OpenClipboard(reinterpret_cast<HWND>(owner)))
        return 0;
    const auto closeClipboard = qScopeGuard([] { CloseClipboard(); });
    const DWORD marker = 0;
    auto exclusion = clipboardBuffer(&marker, sizeof marker);
    if (!exclusion)
        return 0;
    if (!EmptyClipboard() || !SetClipboardData(exclude, exclusion))
    {
        GlobalFree(exclusion);
        return 0;
    }
    const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    auto payload = clipboardBuffer(text.utf16(), bytes);
    if (!payload)
        return 0;
    if (!SetClipboardData(CF_UNICODETEXT, payload))
    {
        if (auto *memory = GlobalLock(payload))
        {
            SecureZeroMemory(memory, bytes);
            GlobalUnlock(payload);
        }
        GlobalFree(payload);
        return 0;
    }
    return GetClipboardSequenceNumber();
}

bool clearPrivateClipboard(WId owner, quint32 sequence)
{
    if (!sequence || GetClipboardSequenceNumber() != sequence)
        return true;
    if (!OpenClipboard(reinterpret_cast<HWND>(owner)))
        return false;
    const auto closeClipboard = qScopeGuard([] { CloseClipboard(); });
    return GetClipboardSequenceNumber() != sequence || EmptyClipboard();
}
}
