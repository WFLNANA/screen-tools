#include "eyes.h"
#include <array>
#include <stdexcept>
#include <windows.h>

using Ramp = std::array<WORD, 768>;
struct Display
{
    QString name, id;
    bool sdr = false;
};
static QString logon()
{
    HANDLE h = nullptr;
    TOKEN_STATISTICS s{};
    DWORD n = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &h))
        return {};
    BOOL ok = GetTokenInformation(h, TokenStatistics, &s, sizeof s, &n);
    CloseHandle(h);
    return ok ? QString("%1-%2").arg(s.AuthenticationId.HighPart).arg(s.AuthenticationId.LowPart) : QString();
}
static QList<Display> displays()
{
    QList<Display> out;
    UINT32 paths = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS)
        return out;
    QList<DISPLAYCONFIG_PATH_INFO> p(paths);
    QList<DISPLAYCONFIG_MODE_INFO> m(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, p.data(), &modes, m.data(), nullptr) != ERROR_SUCCESS)
        return out;
    QSet<QString> cloned;
    for (UINT32 i = 0; i < paths; i++)
    {
        auto &path = p[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
        src.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof src, path.sourceInfo.adapterId,
                      path.sourceInfo.id};
        DISPLAYCONFIG_TARGET_DEVICE_NAME dst{};
        dst.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof dst, path.targetInfo.adapterId,
                      path.targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&src.header) || DisplayConfigGetDeviceInfo(&dst.header))
            continue;
        QString id = QString::fromWCharArray(dst.monitorDevicePath),
                name = QString::fromWCharArray(src.viewGdiDeviceName);
        if (id.isEmpty())
            continue;
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO info{};
        info.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof info, path.targetInfo.adapterId,
                       path.targetInfo.id};
        bool sdr = DisplayConfigGetDeviceInfo(&info.header) == ERROR_SUCCESS && !info.advancedColorEnabled;
        for (const auto &d : out)
            if (d.name == name)
                cloned.insert(name);
        out.append({name, id, sdr});
    }
    for (auto &d : out)
        if (cloned.contains(d.name))
            d.sdr = false;
    return out;
}
struct DisplayDC
{
    HDC h;
    explicit DisplayDC(const QString &name)
        : h(CreateDCW(L"DISPLAY", reinterpret_cast<LPCWSTR>(name.utf16()), nullptr, nullptr))
    {
    }
    ~DisplayDC()
    {
        if (h)
            DeleteDC(h);
    }
};
static QString encode(const Ramp &r)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(r.data()), sizeof r).toBase64());
}
static bool decode(const QJsonValue &v, Ramp &r)
{
    auto b = QByteArray::fromBase64(v.toString().toLatin1());
    if (b.size() != sizeof r)
        return false;
    memcpy(r.data(), b.data(), sizeof r);
    return true;
}
static bool validRamp(const Ramp &ramp)
{
    return ramp[255] != 0 && ramp[511] != 0 && ramp[767] != 0;
}
Eyes::Eyes()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    session = logon();
    file = dir + "/display-" + session + ".json";
    QFile f(file);
    if (f.open(QIODevice::ReadOnly))
    {
        auto obj = QJsonDocument::fromJson(f.readAll()).object();
        if (!session.isEmpty() && obj["session"] == session)
            records = obj["records"].toObject();
    }
}
void Eyes::save()
{
    QSaveFile f(file);
    QByteArray b = QJsonDocument(QJsonObject{{"session", session}, {"records", records}}).toJson();
    if (session.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write(b) != b.size() || !f.commit())
        throw std::runtime_error("无法保存恢复记录，已暂停调整。");
}
bool Eyes::hasGamma() const
{
    for (auto k : records.keys())
        if (k != "window")
            return true;
    return false;
}
QString Eyes::restore(bool gamma, bool color)
{
    QStringList errors;
    if (color && hasGreen())
    {
        auto entry = records.value("window").toObject();
        int index = COLOR_WINDOW;
        COLORREF old = entry["old"].toInt();
        if (GetSysColor(index) == DWORD(entry["new"].toInt()) && !SetSysColors(1, &index, &old))
            errors << "窗口底色恢复失败";
        else
            records.remove("window");
    }
    if (gamma)
        for (auto &d : displays())
        {
            if (!records.contains(d.id) || !d.sdr)
                continue;
            DisplayDC dc(d.name);
            Ramp current{}, base{}, target{};
            auto e = records[d.id].toObject();
            if (!decode(e["old"], base) || !decode(e["new"], target))
            {
                records.remove(d.id);
                continue;
            }
            if (!dc.h || !GetDeviceGammaRamp(dc.h, current.data()))
            {
                errors << "读取显示曲线失败";
                continue;
            }
            Ramp previous{};
            bool ownPrior = decode(e["prior"], previous) && current == previous;
            if ((current == target || ownPrior) && (!SetDeviceGammaRamp(dc.h, base.data()) ||
                                                    !GetDeviceGammaRamp(dc.h, current.data()) || current != base))
            {
                errors << "显示曲线恢复失败";
                continue;
            }
            records.remove(d.id);
        }
    save();
    return errors.join("；");
}
QString Eyes::green(bool on)
{
    if (!on)
        return restore(false, true);
    int idx = COLOR_WINDOW;
    COLORREF old = GetSysColor(idx), value = RGB(204, 232, 207);
    if (hasGreen())
    {
        const auto entry = records.value("window").toObject();
        if (old == DWORD(entry["new"].toInt()))
            return {};
        if (old == DWORD(entry["old"].toInt()))
            return SetSysColors(1, &idx, &value) ? QString{} : QString("系统拒绝恢复豆沙绿底色。");
        records.remove("window");
        save();
        return "检测到外部窗口底色变化，已停止调整。";
    }
    records["window"] = QJsonObject{{"old", int(old)}, {"new", int(value)}};
    save();
    if (!SetSysColors(1, &idx, &value))
    {
        records.remove("window");
        save();
        return "系统拒绝修改窗口底色。";
    }
    return {};
}
QString Eyes::gamma(int strength)
{
    if (!strength)
    {
        yielded.clear();
        return restore(true, false);
    }
    QStringList errors;
    bool applied = false;
    auto list = displays();
    for (auto &d : list)
    {
        if (!d.sdr)
        {
            errors << "HDR、镜像或状态未知的显示器已跳过";
            continue;
        }
        if (yielded.contains(d.id))
        {
            errors << "外部调色已暂停此屏；重新开启可恢复管理";
            continue;
        }
        DisplayDC dc(d.name);
        Ramp current{}, base{}, target{};
        if (!dc.h || !GetDeviceGammaRamp(dc.h, current.data()))
        {
            errors << "显示器不支持读取曲线";
            continue;
        }
        if (!validRamp(current))
        {
            errors << "显示器返回了无效曲线";
            continue;
        }
        base = current;
        auto previous = records.value(d.id).toObject();
        if (!previous.isEmpty())
        {
            Ramp owned{};
            if (!decode(previous["old"], base))
            {
                errors << "原始曲线无效";
                continue;
            }
            // Windows can restore the original curve when the display wakes up.
            if (current != base && (!decode(previous["new"], owned) || owned != current))
            {
                yielded.insert(d.id);
                records.remove(d.id);
                save();
                errors << "检测到外部调色，已停止接管该屏";
                continue;
            }
        }
        if (!validRamp(base))
        {
            records.remove(d.id);
            save();
            errors << "显示器返回了无效曲线";
            continue;
        }
        target = base;
        for (int i = 0; i < 256; i++)
            target[512 + i] = WORD(qRound(base[512 + i] * (1. - 0.055 * qBound(1, strength, 5))));
        if (!previous.isEmpty() && !previous.contains("prior") && current == target)
        {
            applied = true;
            continue;
        }
        records[d.id] = QJsonObject{{"old", encode(base)}, {"new", encode(target)}, {"prior", encode(current)}};
        save();
        Ramp after{};
        BOOL ok = SetDeviceGammaRamp(dc.h, target.data());
        bool read = GetDeviceGammaRamp(dc.h, after.data());
        if (read && after == target)
        {
            auto confirmed = records.value(d.id).toObject();
            confirmed.remove("prior");
            records[d.id] = confirmed;
            save();
            applied = true;
            continue;
        }
        if (read && after == current)
        {
            if (previous.isEmpty())
                records.remove(d.id);
            else
                records[d.id] = previous;
            save();
        }
        errors << (!ok ? "驱动拒绝曲线" : "曲线回读不一致");
    }
    if (!applied && errors.isEmpty())
        errors << "没有可调整的 SDR 显示器";
    errors.removeDuplicates();
    return errors.join("；");
}
