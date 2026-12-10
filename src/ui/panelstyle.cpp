#include "panelstyle.h"
#include <QFontDatabase>
#include <windows.h>
namespace PanelStyle
{
bool darkTheme()
{
    return qApp->property("deskDarkTheme").toBool();
}
Theme theme()
{
    return Theme(qApp->property("deskTheme").toInt());
}
bool softGlow()
{
    return theme() == Theme::Jigui && qApp->property("deskSoftGlow").toBool();
}
QString themeKey(Theme theme)
{
    switch (theme)
    {
    case Theme::Qinglan: return QStringLiteral("qinglan");
    case Theme::Jigui: return QStringLiteral("jigui");
    case Theme::Moyu: return QStringLiteral("moyu");
    case Theme::Chenxi: return QStringLiteral("chenxi");
    default: return QStringLiteral("classic");
    }
}
Theme themeFromKey(const QString &key)
{
    if (key == QLatin1String("qinglan"))
        return Theme::Qinglan;
    if (key == QLatin1String("jigui"))
        return Theme::Jigui;
    if (key == QLatin1String("moyu"))
        return Theme::Moyu;
    if (key == QLatin1String("chenxi"))
        return Theme::Chenxi;
    return Theme::Classic;
}
void setThemeOpacity(int percent)
{
    qApp->setProperty("deskThemeOpacity", qBound(65, percent, 100));
}
void setThemeTransparency(int backgroundPercent, int cardPercent)
{
    qApp->setProperty("deskBackgroundTransparency", qBound(0, backgroundPercent, 100));
    qApp->setProperty("deskCardTransparency", qBound(0, cardPercent, 100));
}

qreal backgroundOpacity()
{
    return 1. - qApp->property("deskBackgroundTransparency").toInt() / 100.;
}

QString cssColor(const QColor &color)
{
    if (color.alpha() >= 255)
        return color.name(QColor::HexRgb);
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}
QString cssGradient(const QColor &from, const QColor &to)
{
    return QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 %1,stop:1 %2)").arg(cssColor(from), cssColor(to));
}

namespace
{
qreal cardOpacity()
{
    return 1. - qApp->property("deskCardTransparency").toInt() / 100.;
}

QColor withOpacity(QColor color, qreal opacity)
{
    color.setAlphaF(color.alphaF() * opacity);
    return color;
}

QColor mixColor(const QColor &a, const QColor &b, double ratio)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * ratio,
                            a.greenF() + (b.greenF() - a.greenF()) * ratio,
                            a.blueF() + (b.blueF() - a.blueF()) * ratio,
                            a.alphaF() + (b.alphaF() - a.alphaF()) * ratio);
}

ThemeTokens buildTokens(Theme theme, bool dark, bool soft)
{
    ThemeTokens t;
    const auto rgba = [](const char *hex, int alpha) {
        QColor c(hex);
        c.setAlpha(alpha);
        return c;
    };
    // Shared semantics: identical meaning in every theme, only the hue family changes.
    t.ok = dark ? QColor("#4bd08f") : QColor("#1f8f5c");
    t.warn = dark ? QColor("#f0b35a") : QColor("#b7791f");
    t.danger = dark ? QColor("#f08b80") : QColor("#c0392b");
    t.recording = dark ? QColor("#ff6b76") : QColor("#e5484d");
    t.dangerSurface = dark ? QColor("#4d3040") : QColor("#fbe7eb");
    t.dangerInk = dark ? QColor("#ffbdc6") : QColor("#a03244");
    t.closeTint = QColor("#dc5364");
    t.hoverAlphaButton = 0.13;
    t.hoverAlphaRow = 0.17;
    t.hoverAlphaMenu = 0.17;
    t.shadowAlpha = dark ? 9 : 4;
    t.shadowAlphaHover = dark ? 18 : 9;
    t.switchKnob = QColor(Qt::white);
    t.pluginTileTint = true;
    t.cursorShadow = QColor(20, 25, 32, 210);
    t.overlayBadge = QColor("#202b3c");
    t.overlayBadgeInk = QColor("#f2f6fd");
    t.overlayBorder = QColor("#54616d");
    t.selectionShadow = QColor("#243041");
    t.overlayEdge = QColor("#71b7ff");
    t.meterInactive = dark ? QColor("#4b5768") : QColor("#dce6ec");

    switch (theme)
    {
    case Theme::Qinglan:
        t.window = dark ? QColor("#192038") : QColor("#f2f6ff");
        t.base = dark ? QColor("#28314d") : QColor("#ffffff");
        t.alternateBase = dark ? QColor("#35405e") : QColor("#e9edfc");
        t.midlight = dark ? QColor("#37316a") : QColor("#eae8ff");
        t.text = dark ? QColor("#edf0ff") : QColor("#151d3b");
        t.placeholder = dark ? QColor("#b6c3e1") : QColor("#4e5c7b");
        t.link = dark ? QColor("#c4b7ff") : QColor("#5944c3");
        t.highlight = dark ? QColor("#6948ca") : QColor("#5944c3");
        t.highlightedText = QColor("#ffffff");
        t.surface = dark ? rgba("#28314e", 231) : rgba("#ffffff", 222);
        t.surfaceBorder = dark ? QColor("#4b567d") : rgba("#151d3b", 22);
        t.divider = dark ? QColor("#4b567d") : QColor("#e1e6f5");
        t.scrollbar = dark ? QColor("#596893") : QColor("#a3b1d1");
        t.sidebar = QColor(Qt::transparent);
        t.sidebarBorder = t.divider;
        t.tintA = dark ? QColor("#28385c") : QColor("#e6eeff");
        t.tintB = dark ? QColor("#37305d") : QColor("#eee8ff");
        t.accentFrom = QColor("#5866d8");
        t.accentTo = QColor("#6b46d6");
        t.accentPressed = QColor("#4935a4");
        t.accentInk = QColor("#ffffff");
        t.hoverTint = dark ? QColor("#afc9ff") : QColor("#547fc0");
        t.iconInk = t.placeholder;
        t.keycapInk = t.placeholder;
        t.keycapSurface = t.base;
        t.keycapBorder = t.surfaceBorder;
        t.switchOff = QColor("#c5cfe0");
        t.switchOn = t.highlight;
        t.bannerFrom = dark ? QColor("#202744") : QColor("#f2f4ff");
        t.bannerMid = dark ? rgba("#202744", 238) : rgba("#eef2ff", 239);
        t.bannerTo = dark ? rgba("#263157", 126) : rgba("#e4ebff", 27);
        t.bannerMarkA = t.link;
        t.bannerMarkB = QColor("#b49df6");
        t.frameTop = dark ? QColor("#252d50") : QColor("#f8faff");
        t.frameBottom = dark ? QColor("#191f37") : QColor("#e2eaff");
        t.frameRim = dark ? QColor("#68749a") : QColor("#eef2fb");
        t.frameAlpha = 0.84;
        t.chart[0] = dark ? QColor("#61d5ac") : QColor("#149a76");
        t.chart[1] = dark ? QColor("#80b4ff") : QColor("#397de5");
        t.chart[2] = dark ? QColor("#c6a1ff") : QColor("#8966cb");
        t.chart[3] = dark ? QColor("#80b4ff") : QColor("#347ee4");
        t.chart[4] = dark ? QColor("#61d5ac") : QColor("#149a76");
        t.chartInactive = dark ? QColor("#4b5768") : QColor("#dce6ec");
        t.hudSurface = dark ? rgba("#242c49", 244) : rgba("#f5f7ff", 244);
        t.hudBorder = dark ? QColor("#66749d") : QColor("#ffffff");
        t.hudInk = t.text;
        t.hudMuted = dark ? QColor("#aab6c7") : QColor("#5f7088");
        t.hudHover = dark ? QColor("#344359") : QColor("#e7eef9");
        t.hudPressed = dark ? QColor("#374e70") : QColor("#dce9ff");
        t.hudAccent = t.link;
        t.hudRing = dark ? QColor("#46566e") : QColor("#d8e3f3");
        t.hudBadge = QColor("#ce8c17");
        t.selectionInk = t.overlayEdge;
        t.selectionRecordingInk = QColor("#ff8190");
        t.meterActive = QColor("#4a74d8");
        t.bannerArtwork = true;
        break;
    case Theme::Jigui:
        t.window = QColor("#0d1322");
        t.base = soft ? QColor("#1b2739") : QColor("#17253a");
        t.alternateBase = soft ? QColor("#263449") : QColor("#1a2c41");
        t.midlight = soft ? QColor("#223844") : QColor("#143644");
        t.text = QColor("#eef4ff");
        t.placeholder = QColor("#a8b6d2");
        t.link = soft ? QColor("#9cd9e4") : QColor("#73f4f1");
        t.highlight = t.link;
        t.highlightedText = QColor("#04141e");
        t.surface = rgba("#121b2c", 242);
        t.surfaceBorder = QColor("#314764");
        t.divider = QColor("#314764");
        t.scrollbar = QColor("#59728e");
        t.sidebar = rgba("#131c2d", 190);
        t.sidebarBorder = t.divider;
        t.tintA = QColor("#152c42");
        t.tintB = QColor("#25213e");
        t.accentFrom = t.link;
        t.accentTo = t.link;
        t.accentPressed = QColor("#75b6c8");
        t.accentInk = t.highlightedText;
        t.hoverTint = QColor("#afc9ff");
        t.iconInk = t.placeholder;
        t.keycapInk = t.placeholder;
        t.keycapSurface = t.base;
        t.keycapBorder = t.surfaceBorder;
        t.switchOff = QColor("#5b6b82");
        t.switchOn = t.highlight;
        t.switchKnob = t.highlightedText;
        t.bannerFrom = QColor("#0b1124");
        t.bannerMid = rgba("#0b1428", 235);
        t.bannerTo = rgba("#0b1428", soft ? 110 : 10);
        t.bannerMarkA = t.link;
        t.bannerMarkB = QColor("#b49df6");
        t.frameTop = QColor("#111c30");
        t.frameBottom = QColor("#0d1322");
        t.frameRim = QColor("#435c7b");
        t.frameAlpha = 0.88;
        t.frameAccentLine = true;
        t.chart[0] = QColor("#61d5ac");
        t.chart[1] = QColor("#80b4ff");
        t.chart[2] = QColor("#c6a1ff");
        t.chart[3] = QColor("#80b4ff");
        t.chart[4] = QColor("#61d5ac");
        t.chartInactive = QColor("#4b5768");
        t.hudSurface = rgba("#0e1727", 246);
        t.hudBorder = QColor("#4a697f");
        t.hudInk = t.text;
        t.hudMuted = QColor("#aab6c7");
        t.hudHover = QColor("#344359");
        t.hudPressed = QColor("#374e70");
        t.hudAccent = t.link;
        t.hudRing = QColor("#46566e");
        t.hudBadge = QColor("#ce8c17");
        t.selectionInk = t.overlayEdge;
        t.selectionRecordingInk = QColor("#ff8190");
        t.meterActive = t.link;
        t.bannerArtwork = true;
        break;
    case Theme::Moyu:
        t.window = dark ? QColor("#17181a") : QColor("#f5f5f3");
        t.base = dark ? QColor("#202124") : QColor("#ffffff");
        t.alternateBase = dark ? QColor("#2a2c2f") : QColor("#ecebe8");
        t.midlight = dark ? QColor("#3a3323") : QColor("#f3e8d2");
        t.text = dark ? QColor("#f0efec") : QColor("#1c1b19");
        t.placeholder = dark ? QColor("#a9a7a0") : QColor("#5f5d57");
        t.link = dark ? QColor("#e8b45a") : QColor("#a06a08");
        t.highlight = dark ? QColor("#c98f2a") : QColor("#b8790f");
        t.highlightedText = dark ? QColor("#1a1405") : QColor("#ffffff");
        t.surface = dark ? rgba("#222428", 236) : rgba("#ffffff", 232);
        t.surfaceBorder = dark ? QColor("#3a3c40") : rgba("#1c1b19", 26);
        t.divider = dark ? QColor("#3a3c40") : QColor("#e4e2dd");
        t.scrollbar = dark ? QColor("#55585d") : QColor("#c4c2bc");
        t.sidebar = QColor(Qt::transparent);
        t.sidebarBorder = t.divider;
        t.tintA = dark ? QColor("#2e2a20") : QColor("#f6ecd8");
        t.tintB = dark ? QColor("#262a2e") : QColor("#e9ecef");
        t.accentFrom = dark ? QColor("#e0a94a") : QColor("#c98f2a");
        t.accentTo = dark ? QColor("#c98f2a") : QColor("#a86a00");
        t.accentPressed = dark ? QColor("#a87420") : QColor("#8a5600");
        t.accentInk = dark ? QColor("#1a1405") : QColor("#ffffff");
        t.hoverTint = dark ? QColor("#e8b45a") : QColor("#a06a08");
        t.iconInk = t.placeholder;
        t.keycapInk = t.placeholder;
        t.keycapSurface = t.base;
        t.keycapBorder = t.surfaceBorder;
        t.switchOff = dark ? QColor("#5a5d62") : QColor("#c9c7c1");
        t.switchOn = t.highlight;
        t.bannerFrom = dark ? QColor("#1c1d20") : QColor("#f8f5ee");
        t.bannerMid = dark ? rgba("#1c1d20", 238) : rgba("#f6f0e4", 239);
        t.bannerTo = dark ? rgba("#28262a", 120) : rgba("#f0e8d6", 40);
        t.bannerMarkA = t.link;
        t.bannerMarkB = QColor("#d8c08a");
        t.frameTop = dark ? QColor("#232528") : QColor("#fbfaf7");
        t.frameBottom = dark ? QColor("#17181a") : QColor("#ece9e2");
        t.frameRim = dark ? QColor("#3f4145") : QColor("#e9e4d9");
        t.frameAlpha = 0.9;
        t.chart[0] = dark ? QColor("#63c796") : QColor("#2f8f5b");
        t.chart[1] = dark ? QColor("#e8b45a") : QColor("#b8790f");
        t.chart[2] = dark ? QColor("#b7a2e8") : QColor("#7a63c9");
        t.chart[3] = dark ? QColor("#e8b45a") : QColor("#b8790f");
        t.chart[4] = dark ? QColor("#63c796") : QColor("#2f8f5b");
        t.chartInactive = dark ? QColor("#4a4c50") : QColor("#dedcd6");
        t.hudSurface = dark ? rgba("#1e1f22", 244) : rgba("#faf9f6", 244);
        t.hudBorder = dark ? QColor("#4a4c50") : QColor("#d9d6cf");
        t.hudInk = t.text;
        t.hudMuted = dark ? QColor("#a9a7a0") : QColor("#6b6860");
        t.hudHover = dark ? QColor("#34363a") : QColor("#efece5");
        t.hudPressed = dark ? QColor("#413c2f") : QColor("#f0e4cb");
        t.hudAccent = t.link;
        t.hudRing = dark ? QColor("#4a4c50") : QColor("#dedbd3");
        t.hudBadge = QColor("#ce8c17");
        t.selectionInk = dark ? QColor("#e8b45a") : QColor("#b8790f");
        t.selectionRecordingInk = QColor("#ff8190");
        t.meterActive = t.highlight;
        break;
    case Theme::Chenxi:
        t.window = dark ? QColor("#1f1714") : QColor("#fff8f3");
        t.base = dark ? QColor("#2a211d") : QColor("#ffffff");
        t.alternateBase = dark ? QColor("#382b25") : QColor("#fdeee6");
        t.midlight = dark ? QColor("#4a2f25") : QColor("#ffe3d6");
        t.text = dark ? QColor("#fff1ea") : QColor("#2b1d17");
        t.placeholder = dark ? QColor("#c2a89c") : QColor("#7a6258");
        t.link = dark ? QColor("#ff9d80") : QColor("#c2452d");
        t.highlight = dark ? QColor("#e2663f") : QColor("#d9522f");
        t.highlightedText = dark ? QColor("#1f120c") : QColor("#ffffff");
        t.surface = dark ? rgba("#2a211d", 236) : rgba("#ffffff", 230);
        t.surfaceBorder = dark ? QColor("#4a3a33") : rgba("#2b1d17", 26);
        t.divider = dark ? QColor("#4a3a33") : QColor("#f3e0d6");
        t.scrollbar = dark ? QColor("#6a544a") : QColor("#e2c9bd");
        t.sidebar = QColor(Qt::transparent);
        t.sidebarBorder = t.divider;
        t.tintA = dark ? QColor("#3d2a22") : QColor("#ffe9df");
        t.tintB = dark ? QColor("#3b3222") : QColor("#fff1d6");
        t.accentFrom = dark ? QColor("#ff8f6b") : QColor("#f0683f");
        t.accentTo = dark ? QColor("#e2663f") : QColor("#d9522f");
        t.accentPressed = dark ? QColor("#b94f2f") : QColor("#b94322");
        t.accentInk = dark ? QColor("#1f120c") : QColor("#ffffff");
        t.hoverTint = dark ? QColor("#ff9d80") : QColor("#c2452d");
        t.iconInk = t.placeholder;
        t.keycapInk = t.placeholder;
        t.keycapSurface = t.base;
        t.keycapBorder = t.surfaceBorder;
        t.switchOff = dark ? QColor("#6b564c") : QColor("#dcc7bd");
        t.switchOn = t.highlight;
        t.bannerFrom = dark ? QColor("#241a16") : QColor("#fff6f0");
        t.bannerMid = dark ? rgba("#241a16", 238) : rgba("#ffeee4", 239);
        t.bannerTo = dark ? rgba("#3a2820", 120) : rgba("#ffe4d6", 40);
        t.bannerMarkA = t.link;
        t.bannerMarkB = QColor("#ffc98a");
        t.frameTop = dark ? QColor("#2c221e") : QColor("#fffaf6");
        t.frameBottom = dark ? QColor("#1f1714") : QColor("#fbe9df");
        t.frameRim = dark ? QColor("#54413a") : QColor("#f5ddd0");
        t.frameAlpha = 0.9;
        t.chart[0] = dark ? QColor("#63c796") : QColor("#2f8f5b");
        t.chart[1] = dark ? QColor("#ff9d80") : QColor("#d9522f");
        t.chart[2] = dark ? QColor("#c9a6ff") : QColor("#8b5fd0");
        t.chart[3] = dark ? QColor("#ff9d80") : QColor("#d9522f");
        t.chart[4] = dark ? QColor("#63c796") : QColor("#2f8f5b");
        t.chartInactive = dark ? QColor("#57463e") : QColor("#f0ddd2");
        t.hudSurface = dark ? rgba("#261c18", 244) : rgba("#fffaf6", 244);
        t.hudBorder = dark ? QColor("#5a463e") : QColor("#f0d6c9");
        t.hudInk = t.text;
        t.hudMuted = dark ? QColor("#c2a89c") : QColor("#7a6258");
        t.hudHover = dark ? QColor("#40302a") : QColor("#fbe9df");
        t.hudPressed = dark ? QColor("#523629") : QColor("#ffd9c7");
        t.hudAccent = t.link;
        t.hudRing = dark ? QColor("#5a463e") : QColor("#f0d6c9");
        t.hudBadge = QColor("#ce8c17");
        t.selectionInk = dark ? QColor("#ff9d80") : QColor("#d9522f");
        t.selectionRecordingInk = QColor("#ff8190");
        t.meterActive = t.highlight;
        break;
    case Theme::Classic:
    default:
        t.window = dark ? QColor("#161c26") : QColor("#f3f5f8");
        t.base = dark ? QColor("#242d3a") : QColor("#ffffff");
        t.alternateBase = dark ? QColor("#303b4b") : QColor("#eef1f6");
        t.midlight = dark ? QColor("#324664") : QColor("#dce8ff");
        t.text = dark ? QColor("#f3f6fd") : QColor("#172338");
        t.placeholder = dark ? QColor("#b4c0d1") : QColor("#56647a");
        t.link = dark ? QColor("#a6c5ff") : QColor("#274fb1");
        t.highlight = dark ? QColor("#395fae") : QColor("#2b56c5");
        t.highlightedText = QColor("#ffffff");
        t.surface = dark ? QColor("#232d3c") : QColor("#ffffff");
        t.surfaceBorder = dark ? QColor("#38465a") : rgba("#172338", 24);
        t.divider = dark ? QColor("#354154") : QColor("#dce2eb");
        t.scrollbar = dark ? QColor("#53617a") : QColor("#aeb9c9");
        t.sidebar = dark ? QColor("#1c2532") : QColor("#f9fafc");
        t.sidebarBorder = t.divider;
        t.tintA = dark ? rgba("#2d476f", 162) : rgba("#dfeaff", 160);
        t.tintB = dark ? rgba("#493c65", 162) : rgba("#e3e3fa", 160);
        t.accentFrom = dark ? QColor("#426ac1") : QColor("#315fc9");
        t.accentTo = dark ? QColor("#3659aa") : QColor("#244aa8");
        t.accentPressed = dark ? QColor("#3156b5") : QColor("#26479c");
        t.accentInk = QColor("#ffffff");
        t.hoverTint = dark ? QColor("#afc9ff") : QColor("#547fc0");
        t.iconInk = dark ? QColor("#c2cede") : QColor("#516078");
        t.keycapInk = t.placeholder;
        t.keycapSurface = t.base;
        t.keycapBorder = t.surfaceBorder;
        t.switchOff = dark ? QColor("#6d7887") : QColor("#8997aa");
        t.switchOn = t.highlight;
        t.bannerFrom = dark ? QColor("#172947") : QColor("#162b50");
        t.bannerMid = dark ? rgba("#172947", 238) : rgba("#1c365f", 239);
        t.bannerTo = dark ? QColor("#284878") : QColor("#31538b");
        t.bannerMarkA = QColor("#f5f8ff");
        t.bannerMarkB = QColor("#84d8f5");
        t.frameTop = dark ? QColor("#1e2633") : QColor("#fbfcfe");
        t.frameBottom = dark ? QColor("#161c26") : QColor("#edf1f6");
        t.frameRim = dark ? QColor("#394459") : QColor("#d4dce8");
        t.frameAlpha = 1.0;
        t.chart[0] = dark ? QColor("#61d5ac") : QColor("#149a76");
        t.chart[1] = dark ? QColor("#80b4ff") : QColor("#397de5");
        t.chart[2] = dark ? QColor("#c6a1ff") : QColor("#8966cb");
        t.chart[3] = dark ? QColor("#80b4ff") : QColor("#347ee4");
        t.chart[4] = dark ? QColor("#61d5ac") : QColor("#149a76");
        t.chartInactive = dark ? QColor("#4b5768") : QColor("#dce6ec");
        t.hudSurface = dark ? QColor("#222c3b") : QColor("#f9fbfe");
        t.hudBorder = dark ? QColor("#46566e") : QColor("#c4d2e4");
        t.hudInk = dark ? QColor("#e8edf6") : QColor("#25364a");
        t.hudMuted = dark ? QColor("#aab6c7") : QColor("#5f7088");
        t.hudHover = dark ? QColor("#344359") : QColor("#e7eef9");
        t.hudPressed = dark ? QColor("#374e70") : QColor("#dce9ff");
        t.hudAccent = t.link;
        t.hudRing = dark ? QColor("#46566e") : QColor("#d8e3f3");
        t.hudBadge = QColor("#ce8c17");
        t.selectionInk = t.overlayEdge;
        t.selectionRecordingInk = QColor("#ff8190");
        t.meterActive = QColor("#4a74d8");
        break;
    }
    // Derived values that must stay consistent inside one theme.
    t.control = t.alternateBase;
    t.controlHover = t.midlight;
    t.controlPressed = t.midlight;
    t.controlDisabledInk = t.placeholder;
    if (t.keycapBorder == t.surfaceBorder && theme == Theme::Classic)
        t.keycapBorder = t.divider;
    return t;
}

ThemeTokens &mutableTokens()
{
    static ThemeTokens current = buildTokens(Theme::Classic, false, false);
    return current;
}
} // namespace

QColor cardFill(const ThemeTokens &theme, bool dark)
{
    return dark ? mixColor(theme.alternateBase, theme.text, .06) : theme.surface;
}

const ThemeTokens &tokens()
{
    return mutableTokens();
}

const ThemeTokens &tokensFor(Theme theme, bool dark, bool soft)
{
    static ThemeTokens cache[5][2][2];
    static bool ready[5][2][2] = {};
    const int themeIndex = int(theme);
    const int darkIndex = dark ? 1 : 0;
    const int softIndex = soft ? 1 : 0;
    if (!ready[themeIndex][darkIndex][softIndex])
    {
        cache[themeIndex][darkIndex][softIndex] = buildTokens(theme, dark, soft);
        ready[themeIndex][darkIndex][softIndex] = true;
    }
    return cache[themeIndex][darkIndex][softIndex];
}

void setTheme(bool dark, Theme theme, bool soft)
{
    installHoverMotion();
    dark = dark || theme == Theme::Jigui;
    qApp->setProperty("deskDarkTheme", dark);
    qApp->setProperty("deskTheme", int(theme));
    qApp->setProperty("deskSoftGlow", soft);
    mutableTokens() = buildTokens(theme, dark, soft);
    const ThemeTokens &t = tokens();
    QPalette pal = qApp->style()->standardPalette();
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        pal.setColor(role, t.text);
    pal.setColor(QPalette::AlternateBase, t.alternateBase);
    pal.setColor(QPalette::Midlight, t.midlight);
    pal.setColor(QPalette::Base, t.base);
    pal.setColor(QPalette::Button, t.base);
    pal.setColor(QPalette::Window, t.window);
    pal.setColor(QPalette::Highlight, t.highlight);
    pal.setColor(QPalette::Link, t.link);
    pal.setColor(QPalette::HighlightedText, t.highlightedText);
    pal.setColor(QPalette::PlaceholderText, t.placeholder);
    qApp->setPalette(pal);
    QApplication::setEffectEnabled(Qt::UI_AnimateCombo, false);
}

QIcon icon(Glyph g, bool tile, QColor lineColor, QColor background, const QImage &artwork)
{
    QPixmap image(128, 128);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(128. / iconTileSize, 128. / iconTileSize);
    QColor neonInk;
    if (tile && theme() == Theme::Jigui && !background.isValid() && artwork.isNull())
    {
        neonInk = qApp->palette().color(QPalette::Link);
        background = QColor("#132f44");
        if (g == Glyph::Video || g == Glyph::RegionRecord || g == Glyph::LongShot)
        {
            neonInk = QColor(softGlow() ? "#b9aacf" : "#c8b4ff");
            background = QColor("#28234a");
        }
        else if (g == Glyph::EntireRecord)
        {
            neonInk = QColor("#ff9ab9");
            background = QColor("#372536");
        }
        else if (g == Glyph::Eye)
        {
            neonInk = QColor("#78efcb");
            background = QColor("#143936");
        }
    }
    if (tile)
    {
        QLinearGradient tone(8, 0, 40, 48);
        if (g == Glyph::Eye)
        {
            tone.setColorAt(0, QColor("#54c39e"));
            tone.setColorAt(1, QColor("#19826e"));
        }
        else if (g == Glyph::Video || g == Glyph::RegionRecord || g == Glyph::EntireRecord)
        {
            tone.setColorAt(0, QColor("#9e87f4"));
            tone.setColorAt(1, QColor("#695ac2"));
        }
        else
        {
            tone.setColorAt(0, QColor("#66a4ff"));
            tone.setColorAt(1, QColor("#3563df"));
        }
        p.setBrush(background.isValid() ? QBrush(background) : QBrush(tone));
        QColor rim = neonInk;
        if (rim.isValid())
            rim.setAlpha(softGlow() ? 94 : 151);
        p.setPen(rim.isValid() ? QPen(rim, 1.2) : Qt::NoPen);
        const int radius = neonInk.isValid() ? 8 : iconTileRadius;
        p.drawRoundedRect(iconTileBounds, radius, radius);
        p.translate(5, 5);
        p.scale(38. / 48, 38. / 48);
    }
    if (!artwork.isNull())
    {
        const QRectF bounds(4, 4, 40, 40);
        const QSizeF size = QSizeF(artwork.size()).scaled(bounds.size(), Qt::KeepAspectRatio);
        const QRectF target(bounds.center() - QPointF(size.width() / 2, size.height() / 2), size);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(target, artwork);
        p.end();
        return QIcon(image);
    }
    const QColor ink = lineColor.isValid() ? lineColor : neonInk.isValid() ? neonInk : tile ? QColor(Qt::white)
        : tokens().iconInk;
    p.setPen(QPen(ink, tile ? 3.0 : 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    if (g == Glyph::Screenshot || g == Glyph::Fullscreen)
    {
        QPainterPath stroke;
        for (auto xy : QList<QPointF>{{9, 11}, {39, 11}, {9, 37}, {39, 37}})
        {
            double dx = xy.x() < 24 ? 8 : -8, dy = xy.y() < 24 ? 8 : -8;
            stroke.moveTo(xy + QPointF(dx, 0));
            stroke.lineTo(xy);
            stroke.lineTo(xy + QPointF(0, dy));
        }
        p.drawPath(stroke);
        if (g == Glyph::Fullscreen)
            p.drawRoundedRect(QRectF(15, 17, 18, 14), 2, 2);
        else
        {
            p.drawLine(17, 29, 28, 18);
            p.drawLine(29, 18, 29, 23);
            p.drawLine(24, 18, 29, 18);
        }
    }
    else if (g == Glyph::RegionRecord || g == Glyph::EntireRecord)
    {
        p.drawRoundedRect(QRectF(6, 10, 36, 26), 4, 4);
        p.drawLine(18, 40, 30, 40);
        if (g == Glyph::RegionRecord)
        {
            QPen pen = p.pen();
            pen.setStyle(Qt::DashLine);
            pen.setWidthF(1.6);
            p.setPen(pen);
            p.drawRect(QRectF(11, 15, 20, 14));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#c43d69"));
        p.drawEllipse(QPointF(35, 17), 3, 3);
    }
    else if (g == Glyph::LongShot)
    {
        p.drawRoundedRect(QRectF(11, 5, 26, 38), 3, 3);
        p.drawLine(24, 13, 24, 34);
        p.drawLine(19, 29, 24, 34);
        p.drawLine(24, 34, 29, 29);
    }
    else if (g == Glyph::Video)
    {
        p.drawRoundedRect(QRectF(6, 13, 25, 22), 4, 4);
        QPainterPath path;
        path.moveTo(31, 20);
        path.lineTo(41, 14);
        path.lineTo(41, 34);
        path.lineTo(31, 28);
        p.drawPath(path);
    }
    else if (g == Glyph::Eye)
    {
        QPainterPath path;
        path.moveTo(5, 24);
        path.cubicTo(15, 7, 33, 7, 43, 24);
        path.cubicTo(33, 41, 15, 41, 5, 24);
        p.drawPath(path);
        p.drawEllipse(QPointF(24, 24), 5.5, 5.5);
    }
    else if (g == Glyph::Toolbox)
    {
        for (int i = 0; i < 4; i++)
            p.drawRoundedRect(QRectF(8 + i % 2 * 18, 8 + i / 2 * 18, 13, 13), 3, 3);
    }
    else if (g == Glyph::Pin)
    {
        p.drawRoundedRect(QRectF(16, 7, 16, 6), 2, 2);
        QPainterPath pin;
        pin.moveTo(19, 13);
        pin.lineTo(19, 22);
        pin.lineTo(13, 27);
        pin.lineTo(13, 31);
        pin.lineTo(35, 31);
        pin.lineTo(35, 27);
        pin.lineTo(29, 22);
        pin.lineTo(29, 13);
        p.drawPath(pin);
        p.drawLine(24, 31, 24, 42);
    }
    else if (g == Glyph::Pipette)
    {
        p.drawLine(21, 12, 36, 27);
        QPainterPath pipette;
        pipette.moveTo(24, 15);
        pipette.lineTo(10, 29);
        pipette.lineTo(8, 40);
        pipette.lineTo(19, 38);
        pipette.lineTo(33, 24);
        pipette.moveTo(26, 17);
        pipette.lineTo(33, 10);
        pipette.cubicTo(39, 4, 45, 11, 40, 17);
        pipette.lineTo(33, 24);
        p.drawPath(pipette);
    }
    else if (g == Glyph::Alarm)
    {
        p.drawEllipse(QPointF(24, 25), 13.5, 13.5);
        p.drawPolyline(QPolygonF{{24, 17}, {24, 25}, {30, 28}});
        p.drawLine(7, 14, 14, 7);
        p.drawLine(34, 7, 41, 14);
        p.drawLine(14, 35, 10, 40);
        p.drawLine(34, 35, 38, 40);
    }
    else if (g == Glyph::Timer)
    {
        p.drawEllipse(QPointF(24, 27), 14, 14);
        p.drawLine(19, 6, 29, 6);
        p.drawLine(24, 6, 24, 13);
        p.drawLine(35, 16, 39, 12);
        p.drawLine(24, 27, 29, 21);
    }
    else if (g == Glyph::Calendar)
    {
        p.drawRoundedRect(QRectF(8, 11, 32, 29), 4, 4);
        p.drawLine(8, 20, 40, 20);
        p.drawLine(17, 7, 17, 15);
        p.drawLine(31, 7, 31, 15);
        p.drawLine(18, 29, 21, 32);
        p.drawLine(21, 32, 29, 26);
    }
    else if (g == Glyph::Memo)
    {
        p.drawRoundedRect(QRectF(12, 6, 28, 36), 4, 4);
        for (int y : {15, 24, 33})
        {
            p.drawLine(7, y, 15, y);
            p.drawLine(21, y, 32, y);
        }
    }
    else if (g == Glyph::Key)
    {
        QPainterPath key;
        key.moveTo(21, 21);
        key.arcTo(QRectF(18, 6, 23, 23), 207, -258);
        key.lineTo(18, 36);
        key.lineTo(13, 36);
        key.lineTo(13, 41);
        key.lineTo(7, 41);
        key.lineTo(7, 34);
        key.closeSubpath();
        p.drawPath(key);
        p.drawEllipse(QPointF(32, 15), 2, 2);
    }
    else if (g == Glyph::Identity || g == Glyph::BankCard || g == Glyph::MemberCard)
    {
        p.drawRoundedRect(QRectF(5, 11, 38, 26), 4, 4);
        if (g == Glyph::Identity)
        {
            p.drawEllipse(QPointF(16, 20), 3.5, 3.5);
            p.drawArc(QRectF(10, 25, 12, 10), 0, 16 * 180);
            p.drawLine(28, 20, 36, 20);
            p.drawLine(28, 28, 36, 28);
        }
        else if (g == Glyph::BankCard)
        {
            p.drawLine(5, 20, 43, 20);
            p.drawLine(12, 29, 22, 29);
        }
        else
        {
            p.drawPolygon(QPolygonF{{16, 17}, {18, 22}, {23, 22}, {19, 26}, {20, 31},
                                     {16, 28}, {12, 31}, {13, 26}, {9, 22}, {14, 22}});
            p.drawLine(28, 22, 36, 22);
            p.drawLine(28, 27, 36, 27);
        }
    }
    else if (g == Glyph::Delete)
    {
        p.drawLine(10, 13, 38, 13);
        p.drawPolyline(QPolygonF{{18, 13}, {19, 9}, {29, 9}, {30, 13}});
        p.drawPolyline(QPolygonF{{14, 17}, {16, 39}, {32, 39}, {34, 17}});
        p.drawLine(21, 20, 21, 34);
        p.drawLine(27, 20, 27, 34);
    }
    else if (g == Glyph::Copy)
    {
        p.drawRoundedRect(QRectF(17, 17, 23, 23), 3, 3);
        QPainterPath back;
        back.moveTo(32, 12);
        back.lineTo(32, 9);
        back.lineTo(9, 9);
        back.lineTo(9, 32);
        back.lineTo(12, 32);
        p.drawPath(back);
    }
    else if (g == Glyph::Add)
    {
        p.drawLine(12, 24, 36, 24);
        p.drawLine(24, 12, 24, 36);
    }
    else if (g == Glyph::EyeOff)
    {
        QPainterPath eye;
        eye.moveTo(17, 16);
        eye.cubicTo(27, 11, 36, 15, 43, 24);
        eye.quadTo(40, 28, 37, 30);
        eye.moveTo(30, 34);
        eye.cubicTo(21, 37, 12, 32, 5, 24);
        eye.quadTo(8, 20, 11, 18);
        p.drawPath(eye);
        p.drawLine(8, 8, 40, 40);
    }
    else if (g == Glyph::Folder)
    {
        QPainterPath path;
        path.moveTo(6, 16);
        path.lineTo(6, 12);
        path.lineTo(19, 12);
        path.lineTo(23, 16);
        path.lineTo(41, 16);
        path.lineTo(41, 36);
        path.lineTo(6, 36);
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(7, 20, 39, 20);
    }
    else if (g == Glyph::Pause)
    {
        p.drawLine(18, 11, 18, 37);
        p.drawLine(30, 11, 30, 37);
    }
    else if (g == Glyph::Stop)
    {
        p.drawRoundedRect(QRectF(12, 12, 24, 24), 3, 3);
    }
    else if (g == Glyph::Exit)
    {
        p.drawArc(QRectF(9, 9, 30, 30), 120 * 16, 300 * 16);
        p.drawLine(24, 5, 24, 23);
    }
    else if (g == Glyph::Device)
    {
        p.drawRoundedRect(QRectF(6, 8, 36, 26), 4, 4);
        p.drawLine(24, 35, 24, 40);
        p.drawLine(15, 40, 33, 40);
    }
    else if (g == Glyph::Network)
    {
        p.drawLine(16, 9, 16, 37);
        p.drawPolyline(QPolygonF{{9, 30}, {16, 37}, {23, 30}});
        p.drawLine(32, 39, 32, 11);
        p.drawPolyline(QPolygonF{{25, 18}, {32, 11}, {39, 18}});
    }
    else if (g == Glyph::Search)
    {
        p.drawEllipse(QRectF(8, 8, 24, 24));
        p.drawLine(29, 29, 40, 40);
    }
    else if (g == Glyph::Rename)
    {
        p.drawLine(8, 13, 28, 13);
        p.drawLine(8, 23, 22, 23);
        p.drawLine(8, 33, 16, 33);
        p.drawPolygon(QPolygonF{{21, 34}, {35, 20}, {41, 26}, {27, 40}, {19, 42}});
    }
    else if (g == Glyph::TextScan)
    {
        p.drawPolyline(QPolygonF{{7, 16}, {7, 8}, {15, 8}});
        p.drawPolyline(QPolygonF{{33, 8}, {41, 8}, {41, 16}});
        p.drawPolyline(QPolygonF{{41, 32}, {41, 40}, {33, 40}});
        p.drawPolyline(QPolygonF{{15, 40}, {7, 40}, {7, 32}});
        p.drawLine(16, 18, 32, 18);
        p.drawLine(16, 24, 32, 24);
        p.drawLine(16, 30, 27, 30);
    }
    else if (g == Glyph::Download)
    {
        p.drawLine(24, 8, 24, 30);
        p.drawPolyline(QPolygonF{{16, 22}, {24, 30}, {32, 22}});
        p.drawPolyline(QPolygonF{{9, 31}, {9, 39}, {39, 39}, {39, 31}});
    }
    else if (g == Glyph::Check)
    {
        p.drawPolyline(QPolygonF{{10, 25}, {20, 34}, {39, 15}});
    }
    else if (g == Glyph::Refresh)
    {
        p.drawArc(QRectF(9, 9, 30, 30), 35 * 16, 267 * 16);
        p.drawPolyline(QPolygonF{{39, 9}, {39, 18}, {30, 18}});
    }
    else if (g == Glyph::Activity)
    {
        p.drawRoundedRect(QRectF(5, 8, 38, 32), 5, 5);
        p.drawPolyline(QPolygonF{{10, 26}, {17, 26}, {21, 17}, {26, 31}, {30, 23}, {38, 23}});
    }
    else if (g == Glyph::Panel)
    {
        p.drawRoundedRect(QRectF(6, 10, 36, 28), 4, 4);
        p.drawLine(17, 11, 17, 37);
    }
    else if (g == Glyph::Settings)
    {
        p.drawEllipse(QPointF(24, 24), 12, 12);
        p.drawEllipse(QPointF(24, 24), 4, 4);
        p.translate(24, 24);
        for (int i = 0; i < 8; ++i)
        {
            p.drawLine(0, -13, 0, -16);
            p.rotate(45);
        }
    }
    else if (g == Glyph::Close)
    {
        p.drawLine(14, 14, 34, 34);
        p.drawLine(34, 14, 14, 34);
    }
    else if (g == Glyph::Minimize)
        p.drawLine(13, 28, 35, 28);
    else if (g == Glyph::Lock || g == Glyph::Unlock)
    {
        QPainterPath shackle;
        const qreal left = g == Glyph::Lock ? 16 : 20;
        shackle.moveTo(left, g == Glyph::Lock ? 22 : 16);
        shackle.arcTo(QRectF(left, 8, 16, 16), 180, -180);
        shackle.lineTo(left + 16, 22);
        p.drawPath(shackle);
        p.drawRoundedRect(QRectF(12, 22, 24, 16), 3, 3);
        p.drawLine(24, 28, 24, 32);
    }
    else if (g == Glyph::Previous || g == Glyph::Next)
    {
        const int direction = g == Glyph::Previous ? -1 : 1;
        p.drawPolyline(QPolygonF{{24. - direction * 4, 14}, {24. + direction * 5, 24},
                                 {24. - direction * 4, 34}});
    }
    else if (g == Glyph::Play)
    {
        QPainterPath path;
        path.moveTo(16, 9);
        path.lineTo(38, 24);
        path.lineTo(16, 39);
        path.closeSubpath();
        p.drawPath(path);
    }
    else if (g == Glyph::Info)
    {
        p.drawEllipse(QPointF(24, 24), 17, 17);
        p.drawPoint(24, 16);
        p.drawLine(24, 23, 24, 32);
    }
    else if (g == Glyph::Warning)
    {
        p.drawPolygon(QPolygonF{{24, 7}, {42, 39}, {6, 39}});
        p.drawLine(24, 18, 24, 27);
        p.drawPoint(24, 33);
    }
    else
    {
        p.drawEllipse(QPointF(24, 24), 13, 13);
        p.drawEllipse(QPointF(24, 24), 4, 4);
    }
    return QIcon(image);
}
// Only shade the silhouette. Text and live charts can paint directly at the display's resolution.
static void drawShadow(QPainter &p, QRectF box, qreal radius, int spread, int dy, int opacity)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath outside;
    outside.addRect(box.adjusted(-spread, -spread, spread, spread + dy));
    outside.addRoundedRect(box, radius, radius);
    p.setClipPath(outside, Qt::IntersectClip);
    p.setPen(Qt::NoPen);
    QColor ink = darkTheme() ? QColor(0, 5, 12) : QColor(31, 54, 80);
    for (int i = spread; i >= 1; --i)
    {
        ink.setAlpha(qRound(opacity * (spread + 1. - i) / spread));
        p.setBrush(ink);
        p.drawRoundedRect(box.translated(0, dy).adjusted(-i, -i, i, i), radius + i, radius + i);
    }
    p.restore();
}

void paintFloatingSurface(QPainter &painter, const QRectF &bounds, qreal radius)
{
    drawShadow(painter, bounds, radius, 6, 2, darkTheme() ? 19 : 12);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    auto surface = qApp->palette().color(QPalette::Base);
    surface.setAlpha(255);
    painter.setBrush(surface);
    painter.drawRoundedRect(bounds, radius, radius);
    painter.restore();
}

class AdaptiveRow final : public QBoxLayout
{
    int horizontalWidth;

  public:
    AdaptiveRow(int horizontalWidth, int spacing) : QBoxLayout(TopToBottom), horizontalWidth(horizontalWidth)
    {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(spacing);
    }

    QSize minimumSize() const override
    {
        // The horizontal layout must be able to shrink through its own breakpoint.
        return {0, QBoxLayout::minimumSize().height()};
    }

    void setGeometry(const QRect &bounds) override
    {
        setDirection(bounds.width() >= horizontalWidth ? LeftToRight : TopToBottom);
        QBoxLayout::setGeometry(bounds);
    }
};

QBoxLayout *adaptiveRow(QVBoxLayout &parent, int horizontalWidth, int spacing)
{
    auto *row = new AdaptiveRow(horizontalWidth, spacing);
    parent.addLayout(row);
    return row;
}

class CardShadow final : public QGraphicsEffect
{
    QWidget *card;
    QVariantAnimation hover;
    double level = 0.;

  public:
    explicit CardShadow(QWidget *w) : QGraphicsEffect(w), card(w)
    {
        hover.setEasingCurve(QEasingCurve::OutCubic);
        connect(&hover, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            level = v.toDouble();
            update();
        });
        w->installEventFilter(this);
    }
    QRectF boundingRectFor(const QRectF &rect) const override
    {
        return rect.marginsAdded(QMarginsF(cardShadowMargins));
    }
    bool eventFilter(QObject *, QEvent *event) override
    {
        const auto type = event->type();
        if (type != QEvent::Enter && type != QEvent::Leave && type != QEvent::Hide && type != QEvent::EnabledChange)
            return false;
        const double target = (type == QEvent::Enter || (type == QEvent::EnabledChange && card->underMouse())) && card->isEnabled() ? 1. : 0.;
        hover.stop();
        if (motionEnabled() && type != QEvent::Hide && level != target)
        {
            hover.setDuration(qMax(40, qRound(180 * qAbs(target - level))));
            hover.setStartValue(level);
            hover.setEndValue(target);
            hover.start();
        }
        else
        {
            level = target;
            update();
        }
        return false;
    }
    void draw(QPainter *p) override
    {
        const ThemeTokens &t = tokens();
        const int alpha = qRound((t.shadowAlpha + (t.shadowAlphaHover - t.shadowAlpha) * level) * cardOpacity());
        drawShadow(*p, QRectF(card->rect()), t.radiusCard, qRound(6 + level * 3), qRound(2 + level), alpha);
        drawSource(p);
    }
};

QFrame *surfaceCard()
{
    auto *frame = new QFrame;
    frame->setObjectName("whiteCard");
    frame->setGraphicsEffect(new CardShadow(frame));
    return frame;
}

QVBoxLayout *workspaceSurface(QBoxLayout &parent, int stretch)
{
    auto *surface = surfaceCard();
    surface->setObjectName("workspaceSurface");
    parent.addWidget(surface, stretch);
    auto *layout = new QVBoxLayout(surface);
    layout->setContentsMargins(workspaceInset, workspaceInset, workspaceInset, workspaceInset);
    layout->setSpacing(cardGap);
    return layout;
}

void addWorkspaceField(QFormLayout &form, const QString &name, QWidget &field)
{
    auto *label = new QLabel(name);
    label->setBuddy(&field);
    auto *controls = new QHBoxLayout;
    controls->setContentsMargins(0, 0, 0, 0);
    controls->addStretch();
    field.setMinimumWidth(168);
    controls->addWidget(&field);
    form.addRow(label, controls);
}

QFrame *sectionDivider()
{
    auto *divider = new QFrame;
    divider->setObjectName("workspaceDivider");
    divider->setFixedHeight(1);
    return divider;
}

QFrame *toolBar()
{
    auto *frame = new QFrame;
    frame->setObjectName("deskToolBar");
    return frame;
}

class SectionTabs final : public QTabBar
{
  protected:
    void paintEvent(QPaintEvent *event) override
    {
        QTabBar::paintEvent(event);
        if (!hasFocus() || !window()->testAttribute(Qt::WA_KeyboardFocusChange) || currentIndex() < 0)
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(property("accentSelected").toBool() ? tokens().accentInk : palette().color(QPalette::Link));
        const auto tab = tabRect(currentIndex());
        painter.drawRoundedRect(QRectF(tab.center().x() - 8, tab.bottom() - 4, 16, 2), 1, 1);
    }
};

QTabBar *sectionTabs()
{
    auto *tabs = new SectionTabs;
    tabs->setProperty("sectionTabs", true);
    tabs->setExpanding(false);
    tabs->setDrawBase(false);
    tabs->setFocusPolicy(Qt::StrongFocus);
    return tabs;
}

class ActivityIndicator final : public QWidget
{
  public:
    ActivityIndicator()
    {
        setFixedSize(20, 20);
        timer.setInterval(50);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!motionEnabled())
            {
                timer.stop();
                return;
            }
            angle = (angle + 24) % 360;
            update();
        });
    }

  protected:
    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        if (motionEnabled())
            timer.start();
    }

    void hideEvent(QHideEvent *event) override
    {
        timer.stop();
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto ring = QRectF(rect()).adjusted(3, 3, -3, -3);
        auto ink = palette().color(QPalette::WindowText);
        ink.setAlpha(50);
        painter.setPen(QPen(ink, 2));
        painter.drawEllipse(ring);
        painter.setPen(QPen(palette().color(QPalette::Link), 2, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(ring, (90 - angle) * 16, 105 * 16);
    }

  private:
    QTimer timer;
    int angle = 0;
};

QWidget *activityIndicator()
{
    return new ActivityIndicator;
}

void styleDialog(QDialog &dialog)
{
    dialog.setStyleSheet(stylesheet());
}

void information(QWidget *parent, const QString &title, const QString &text, QMessageBox::Icon icon)
{
    QMessageBox box(icon, title, text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    styleDialog(box);
    auto *close = box.addButton("确定", QMessageBox::AcceptRole);
    close->setObjectName("accent");
    box.setDefaultButton(close);
    box.setEscapeButton(close);
    box.exec();
}

bool confirm(QWidget *parent, const QString &title, const QString &text, const QString &action)
{
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    box.setTextFormat(Qt::PlainText);
    styleDialog(box);
    auto *accept = box.addButton(action, QMessageBox::AcceptRole);
    auto *cancel = box.addButton("取消", QMessageBox::RejectRole);
    accept->setObjectName("accent");
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    return box.clickedButton() == accept;
}
class WorkspaceActionIcon final : public QLabel
{
    const Glyph glyph;

    void refresh()
    {
        setPixmap(icon(glyph, false, isEnabled() ? tokens().link : tokens().controlDisabledInk)
                      .pixmap(size(), devicePixelRatioF()));
    }

  protected:
    void changeEvent(QEvent *event) override
    {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::EnabledChange)
            refresh();
    }

  public:
    explicit WorkspaceActionIcon(Glyph glyph) : glyph(glyph)
    {
        setFixedSize(22, 22);
        refresh();
    }
};

QPushButton *workspaceAction(Glyph glyph, const QString &name, const QString &detail, const QString &shortcut)
{
    auto *button = new QPushButton;
    button->setObjectName("workspaceAction");
    button->setProperty("deskHoverDelegated", true);
    button->setGraphicsEffect(new CardShadow(button));
    button->setAccessibleName(name);
    button->setAccessibleDescription(detail);
    button->setCursor(Qt::PointingHandCursor);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    button->setProperty("primaryAction", !shortcut.isEmpty());

    auto *line = new QHBoxLayout(button);
    line->setContentsMargins(cardGap, controlGap, cardGap, controlGap);
    line->setSpacing(cardGap);
    line->addWidget(new WorkspaceActionIcon(glyph));

    auto *words = new QVBoxLayout;
    words->setSpacing(textGap);
    words->setAlignment(Qt::AlignVCenter);
    line->addLayout(words, 1);

    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(controlGap);
    auto *title = new QLabel(name);
    title->setObjectName("workspaceActionTitle");
    titleRow->addWidget(title);
    if (!shortcut.isEmpty())
    {
        auto *key = new QLabel(shortcut);
        key->setObjectName("keycap");
        titleRow->addWidget(key);
    }
    titleRow->addStretch();
    words->addLayout(titleRow);
    auto *caption = new QLabel(detail);
    caption->setObjectName("muted");
    caption->setWordWrap(true);
    words->addWidget(caption);

    for (auto *child : button->findChildren<QWidget *>())
        child->setAttribute(Qt::WA_TransparentForMouseEvents);
    return button;
}
class Switch final : public QCheckBox
{
    QVariantAnimation slide;
    qreal position = 0;

  public:
    explicit Switch(const QString &name)
    {
        setAccessibleName(name);
        setFixedSize(44, 24);
        slide.setEasingCurve(QEasingCurve::OutCubic);
        connect(&slide, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            position = value.toReal();
            update();
        });
        connect(this, &QCheckBox::toggled, this, [this](bool on) {
            slide.stop();
            const qreal target = on ? 1.0 : 0.0;
            if (!isVisible() || !motionEnabled())
            {
                position = target;
                update();
                return;
            }
            slide.setStartValue(position);
            slide.setEndValue(target);
            slide.setDuration(qMax(40, qRound(155 * qAbs(target - position))));
            slide.start();
        });
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

  protected:
    bool hitButton(const QPoint &pt) const override
    {
        return rect().contains(pt);
    }
    void paintEvent(QPaintEvent *) override
    {
        const ThemeTokens &t = tokens();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(0.55);
        p.setPen(Qt::NoPen);
        const qreal level = slide.state() == QAbstractAnimation::Running ? position : (isChecked() ? 1.0 : 0.0);
        p.setBrush(mixColor(t.switchOff, t.switchOn, level));
        p.drawRoundedRect(QRectF(2, 2, 40, 20), 10, 10);
        p.setBrush(t.switchKnob);
        p.drawEllipse(QPointF(12 + 20 * level, 12), 7, 7);
        if (property("deskFocusRing").toBool() && hasFocus())
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(t.link, 1.4));
            p.drawRoundedRect(QRectF(0.8, 0.8, 42.4, 22.4), 11, 11);
        }
    }
};
QCheckBox *toggle(const QString &name)
{
    return new Switch(name);
}
TitleBar::TitleBar(QWidget *parent, const std::function<void()> &lockScreen,
                   const std::function<void()> &openFolder) : QWidget(parent)
{
    setFixedHeight(40);
    auto *r = new QHBoxLayout(this);
    r->setContentsMargins(8, 0, 6, 0);
    r->setSpacing(2);
    r->addStretch();
    auto make = [&](Glyph g, const QString &name, const char *objectName) {
        auto *b = new QToolButton;
        b->setProperty("deskGlyph", int(g));
        b->setIconSize({18, 18});
        b->setAccessibleName(name);
        b->setObjectName(objectName);
        b->setFixedSize(34, 26);
        r->addWidget(b);
        return b;
    };
    if (openFolder)
    {
        auto *folder = make(Glyph::Folder, "打开保存目录", "folderShortcut");
        folder->setFocusPolicy(Qt::TabFocus);
        connect(folder, &QToolButton::clicked, this, openFolder);
    }
    if (lockScreen)
    {
        auto *lock = make(Glyph::Lock, "锁屏", "lockWindow");
        lock->setFocusPolicy(Qt::TabFocus);
        connect(lock, &QToolButton::clicked, this, lockScreen);
    }
    connect(make(Glyph::Minimize, "最小化", "windowControl"), &QToolButton::clicked, this,
            [this] { window()->showMinimized(); });
    connect(make(Glyph::Close, "关闭面板", "closeWindow"), &QToolButton::clicked, this, [this] { window()->close(); });
    refreshIcons();
}
void TitleBar::refreshIcons()
{
    const QColor ink = tokens().iconInk;
    for (auto *button : findChildren<QToolButton *>(Qt::FindDirectChildrenOnly))
        button->setIcon(icon(Glyph(button->property("deskGlyph").toInt()), false, ink));
}
void TitleBar::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && window()->windowHandle())
        window()->windowHandle()->startSystemMove();
}
void FolderLabel::setPath(const QString &p)
{
    path = QDir::toNativeSeparators(p);
    setAccessibleDescription(path);
    setMinimumWidth(15);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    updatePath();
}
void FolderLabel::updatePath()
{
    setText(fontMetrics().elidedText(path, Qt::ElideMiddle, qMax(10, width() - 2)));
}
void FolderLabel::resizeEvent(QResizeEvent *e)
{
    QLabel::resizeEvent(e);
    updatePath();
}
void FolderLabel::changeEvent(QEvent *e)
{
    QLabel::changeEvent(e);
    if (e->type() == QEvent::FontChange)
        updatePath();
}
class ChoiceDelegate final : public QStyledItemDelegate
{
    QComboBox *owner;

  public:
    explicit ChoiceDelegate(QComboBox *box) : QStyledItemDelegate(box), owner(box)
    {
    }
    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &i) const override
    {
        auto size = QStyledItemDelegate::sizeHint(opt, i);
        return {size.width() + 54, qMax(40, size.height() + 14)};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        const ThemeTokens &t = tokens();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        bool current = index.row() == owner->currentIndex();
        const bool active = opt.state.testFlag(QStyle::State_Selected) && owner->view()->window()->testAttribute(Qt::WA_KeyboardFocusChange);
        QRect r = opt.rect.adjusted(3, 1, -3, -1);
        if (active || current)
        {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? t.controlHover : t.control);
            p->drawRoundedRect(r, t.radiusChip + 2, t.radiusChip + 2);
        }
        QRect label = r.adjusted(11, 0, -29, 0);
        p->setFont(owner->font());
        p->setPen(current ? t.link : owner->palette().color(QPalette::Text));
        p->drawText(label, Qt::AlignVCenter | Qt::AlignLeft,
                    opt.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, label.width()));
        if (current)
        {
            auto c = r.center();
            int x = r.right() - 17;
            p->setBrush(t.highlight);
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(x, c.y()), 8, 8);
            p->setPen(QPen(t.switchKnob, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawPolyline(QPolygonF{{double(x - 4), double(c.y())},
                                      {double(x - 1), double(c.y() + 3)},
                                      {double(x + 5), double(c.y() - 3)}});
        }
        p->restore();
    }
};
QScreen *controlScreen(const QWidget &trigger)
{
    if (auto *screen = QGuiApplication::screenAt(trigger.mapToGlobal(trigger.rect().center())))
        return screen;
    return trigger.screen();
}

QRect controlPopupBounds(const QWidget &anchor, QSize desired, const QScreen &screen)
{
    constexpr int gap = 3;
    const QRect work = screen.availableGeometry().adjusted(4, 4, -4, -4);
    const QRect field(anchor.mapToGlobal(QPoint()), anchor.size());
    const int below = work.bottom() - field.bottom() - gap;
    const int above = field.top() - work.top() - gap;
    const bool up = desired.height() > below && above > below;
    const QSize size(qBound(1, desired.width(), work.width()),
                     qBound(1, desired.height(), qMax(1, qMin(work.height(), up ? above : below))));
    const int y = up ? field.top() - gap - size.height() : field.bottom() + 1 + gap;
    return QRect(QPoint(qBound(work.left(), field.left(), work.right() + 1 - size.width()),
                        qBound(work.top(), y, work.bottom() + 1 - size.height())), size);
}

class ChoiceBox final : public QComboBox
{
    QRect openingBounds;
  public:
    ChoiceBox()
    {
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(36);
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setStyleSheet("QComboBox { combobox-popup: 0; }");
        auto *list = new QListView;
        list->setProperty("deskMotionRows", true);
        list->setMouseTracking(true);
        list->setFrameStyle(QFrame::NoFrame);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setView(list);
        setItemDelegate(new ChoiceDelegate(this));
        setMaxVisibleItems(8);
        auto *popup = list->window();
        popup->setObjectName("choicePopup");
        roundWindow(*popup, 13);
        popup->setStyleSheet("QFrame#choicePopup{background:transparent;border:0;padding:12px;} "
                             "QListView{background:transparent;border:0;outline:0;}");
        list->viewport()->setAutoFillBackground(false);
        popup->installEventFilter(this);
    }

    void showPopup() override
    {
        int contentWidth = 160;
        for (int row = 0; row < count(); ++row)
            contentWidth = qMax(contentWidth, fontMetrics().horizontalAdvance(itemText(row)) + 72);
        if (!count())
            return;
        auto *popup = view()->window();
        auto *screen = controlScreen(*this);
        popup->setScreen(screen);
        popup->ensurePolished();
        const auto padding = popup->contentsMargins();
        int height = padding.top() + padding.bottom();
        for (int row = 0; row < qMin(count(), maxVisibleItems()); ++row)
            height += view()->sizeHintForRow(row);
        const QSize desired(qMax(width(), qMin(480, contentWidth)), height);
        QScopedValueRollback<QRect> placing(openingBounds, controlPopupBounds(*this, desired, *screen));
        popup->setMinimumWidth(openingBounds.width());
        QComboBox::showPopup();
    }

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        // Qt computes its own popup geometry in showPopup(). Correct its pending move/resize
        // before native mapping, keeping the built-in combo selection and keyboard handling.
        if (openingBounds.isValid() && object == view()->window() &&
            (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show))
        {
            auto *popup = view()->window();
            if (popup->geometry() != openingBounds)
                popup->setGeometry(openingBounds);
        }
        return QComboBox::eventFilter(object, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        const bool expanded = view()->isVisible();
        const bool transparent = property("deskTransparentControl").toBool();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool active = isEnabled() && (hasFocus() || expanded);
        if (!transparent || active)
        {
            QColor fill = palette().color(active ? QPalette::Midlight : QPalette::AlternateBase);
            if (transparent)
                fill.setAlpha(90);
            p.setPen(Qt::NoPen);
            p.setBrush(fill);
            p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 9, 9);
        }
        auto inner = rect().adjusted(12, 0, -29, 0);
        const auto ink = palette().color(isEnabled() ? QPalette::Text : QPalette::PlaceholderText);
        p.setPen(ink);
        p.drawText(inner, Qt::AlignVCenter | Qt::AlignLeft,
                   fontMetrics().elidedText(currentText(), Qt::ElideMiddle, inner.width()));
        if (!transparent)
        {
            p.setBrush(theme() != Theme::Classic ? palette().color(QPalette::Base) : QColor(darkTheme() ? "#465366" : "#ffffff"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(width()-28, height()/2.-10, 22, 20), 6, 6);
        }
        p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        double x = width() - 16, y = height() / 2., v = expanded ? -1 : 1;
        p.drawPolyline(QPolygonF{{x - 4, y - v * 2}, {x, y + v * 2}, {x + 4, y - v * 2}});
    }
};
QComboBox *choiceBox()
{
    return new ChoiceBox;
}
// Paint straight into the per-pixel alpha surface. A one-bit window region would staircase the arc.
class RoundedSurface final : public QObject
{
    int radius;

  public:
    RoundedSurface(QWidget &w, int value) : QObject(&w), radius(value)
    {
        w.installEventFilter(this);
    }
    bool eventFilter(QObject *watched, QEvent *e) override
    {
        if (e->type() != QEvent::Paint)
            return false;
        auto *w = static_cast<QWidget *>(watched);
        bool menu = qobject_cast<QMenu *>(w);
        QPainter p(w);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(w->rect(), Qt::transparent);
        p.setRenderHint(QPainter::Antialiasing);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        const ThemeTokens &t = tokens();
        const bool panel = w->objectName() == "panel";
        const bool opaquePanel = panel && w->property("deskOpaquePanel").toBool();
        const bool control = w->objectName() == "choicePopup" || w->objectName() == "timePopup";
        const int margin = panel ? panelShadowMargin : (menu || control) ? 8 : 0;
        const QRectF box = QRectF(w->rect()).adjusted(margin, margin, -margin, -margin);
        const int shapeRadius = panel ? t.radiusPanel : radius;
        if (margin)
            drawShadow(p, box, shapeRadius, control ? 4 : margin - 3, control ? 2 : 3, darkTheme() ? 18 : 12);
        QLinearGradient surface(box.topLeft(), box.bottomRight());
        surface.setColorAt(0, t.frameTop);
        surface.setColorAt(1, t.frameBottom);
        p.setPen(Qt::NoPen);
        if (panel)
        {
            const QVariant frameOpacity = qApp->property("deskThemeOpacity");
            if (!opaquePanel)
                p.setOpacity(frameOpacity.isValid() ? frameOpacity.toInt() / 100. : t.frameAlpha);
            p.setPen(t.frameRim);
            p.setBrush(surface);
            p.drawRoundedRect(box, shapeRadius, shapeRadius);
            p.setOpacity(1.);
            p.setPen(Qt::NoPen);
        }

        const int frameInset = panel ? 4 : 0;
        const auto interior = box.adjusted(frameInset, frameInset, -frameInset, -frameInset);
        if (panel)
        {
            // Replace the inner fill so the frame does not show through it.
            // Keep a nearly clear hit surface for dragging and resizing on Windows.
            const qreal opacity = opaquePanel ? 1. : qMax(1. / 255., backgroundOpacity());
            surface.setColorAt(0, withOpacity(t.frameTop, opacity));
            surface.setColorAt(1, withOpacity(t.frameBottom, opacity));
            p.setCompositionMode(QPainter::CompositionMode_Source);
        }
        p.setBrush(surface);
        p.drawRoundedRect(interior, shapeRadius - frameInset, shapeRadius - frameInset);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        if (panel && t.frameAccentLine)
        {
            const QPointF start = box.topLeft() + QPointF(shapeRadius + 6, 0);
            const QPointF end = start + QPointF(70, 0);
            QLinearGradient neon(start, end);
            neon.setColorAt(0, t.link);
            neon.setColorAt(1, Qt::transparent);
            p.setPen(QPen(neon, 1.4));
            p.drawLine(start, end);
        }
        return false;
    }
};
void roundWindow(QWidget &widget, int radius)
{
    if (widget.windowType() == Qt::Popup)
        widget.setWindowFlag(Qt::NoDropShadowWindowHint);
    widget.setWindowFlag(Qt::FramelessWindowHint);
    widget.setAttribute(Qt::WA_TranslucentBackground);
    widget.setAutoFillBackground(false);
    new RoundedSurface(widget, radius);
}
void enablePanelResize(QWidget &widget)
{
    if (QGuiApplication::platformName() != "windows")
        return;
    // Let Windows handle the resize loop while the widget draws its own frame.
    const auto hwnd = reinterpret_cast<HWND>(widget.winId());
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_THICKFRAME);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                                               SWP_NOACTIVATE);
}

bool panelResizeEvent(QWidget &widget, void *message, qintptr *result)
{
    const auto *event = static_cast<const MSG *>(message);
    if (event->message == WM_NCCALCSIZE)
    {
        *result = 0;
        return true;
    }
    if (event->message != WM_NCHITTEST || !widget.isVisible() || widget.isMaximized() || widget.isFullScreen())
        return false;

    POINT hit{static_cast<short>(LOWORD(event->lParam)), static_cast<short>(HIWORD(event->lParam))};
    ScreenToClient(event->hwnd, &hit);
    RECT client{};
    GetClientRect(event->hwnd, &client);
    const qreal scale = widget.devicePixelRatioF();
    const QPointF pos(hit.x / scale, hit.y / scale);
    constexpr int inset = panelShadowMargin;
    const QRectF face = QRectF(0, 0, client.right / scale, client.bottom / scale)
                            .adjusted(inset, inset, -inset, -inset);
    if (!face.adjusted(-4, -4, 4, 4).contains(pos))
    {
        *result = HTTRANSPARENT;
        return true;
    }
    constexpr int grip = 8;
    constexpr int corner = 24;
    const qreal left = pos.x() - face.left(), right = face.right() - pos.x();
    const qreal top = pos.y() - face.top(), bottom = face.bottom() - pos.y();
    if (left < grip)
        *result = top < corner ? HTTOPLEFT : bottom < corner ? HTBOTTOMLEFT : HTLEFT;
    else if (right < grip)
        *result = top < corner ? HTTOPRIGHT : bottom < corner ? HTBOTTOMRIGHT : HTRIGHT;
    else if (top < grip)
        *result = left < corner ? HTTOPLEFT : right < corner ? HTTOPRIGHT : HTTOP;
    else if (bottom < grip)
        *result = left < corner ? HTBOTTOMLEFT : right < corner ? HTBOTTOMRIGHT : HTBOTTOM;
    else
        *result = HTCLIENT;
    return true;
}

void styleMenu(QMenu &menu)
{
    if (!menu.property("smoothCorners").toBool())
    {
        menu.setWindowFlag(Qt::NoDropShadowWindowHint);
        roundWindow(menu, 10);
        menu.setProperty("smoothCorners", true);
        menu.setProperty("deskHoverDelegated", true);
    }
    menu.setSeparatorsCollapsible(true);
    menu.setMinimumWidth(248);
    const ThemeTokens &t = tokens();
    menu.setStyleSheet(QStringLiteral(R"(
        QMenu{background:transparent;color:palette(text);border:0;padding:14px 14px;font-size:13px;}
        QMenu::item{padding:9px 16px 9px 29px;border:0;border-radius:%5px;}
        QMenu#trayMenu::item{padding-left:10px;}
        QMenu::item:selected:enabled{color:%1;background:%2;}
        QMenu::item:disabled{color:%3;}
        QMenu::separator{height:1px;background:%4;margin:5px 7px;}
        QMenu::icon{padding-left:7px;}
        QMenu#trayMenu::icon{left:6px;}
    )").arg(cssColor(t.link), cssColor(t.controlHover), cssColor(mixColor(t.placeholder, t.window, 0.35)),
             cssColor(t.divider))
             .arg(t.radiusChip));
}
QFont interfaceFont(const QString &family)
{
    QStringList families{"Microsoft YaHei UI", "Microsoft YaHei", "Segoe UI"};
    if (!family.isEmpty() && QFontDatabase::hasFamily(family))
    {
        families.removeAll(family);
        families.prepend(family);
    }
    QFont font;
    font.setFamilies(families);
    font.setPixelSize(14);
    return font;
}

QString fieldStylesheet()
{
    return QStringLiteral(R"(
QLineEdit,QPlainTextEdit,QAbstractSpinBox,QKeySequenceEdit{background:palette(alternate-base);color:palette(text);border:1px solid palette(midlight);outline:0;border-radius:8px;padding:6px 10px;font-size:13px;}
QLineEdit:focus,QPlainTextEdit:focus,QAbstractSpinBox:focus,QKeySequenceEdit:focus{background:palette(base);border-color:palette(link);}
QLineEdit:disabled,QPlainTextEdit:disabled,QAbstractSpinBox:disabled,QKeySequenceEdit:disabled{color:palette(placeholder-text);}
QAbstractSpinBox QLineEdit,QAbstractSpinBox QLineEdit:focus,QKeySequenceEdit QLineEdit,QKeySequenceEdit QLineEdit:focus{background:transparent;border:0;padding:0;}
QPlainTextEdit#ocrResult{font-size:15px;}
)");
}

namespace
{
// One stylesheet for every theme. Only colours and radii come from the tokens, so components,
// states and interaction rules stay identical no matter which theme is active.
QString themedStylesheet()
{
    const ThemeTokens &t = tokens();
    const bool dark = darkTheme();
    const QColor surface = cardFill(t, dark);
    const QColor inset = mixColor(t.window, t.alternateBase, dark ? .52 : .78);
    const qreal opacity = cardOpacity();
    QString style = QStringLiteral(R"(
QWidget#panel{color:{{text}};background:transparent;border:0;}
QFrame#sidebar{background:{{sidebar}};border-right:1px solid {{sidebarBorder}};border-bottom-left-radius:16px;}
QFrame#panelBody{background:transparent;border:0;}
QDialog{background:{{window}};}
QLabel{background:transparent;color:{{text}};}
QLabel#appTitle{font-size:15px;font-weight:600;}
QLabel#section,QLabel#cardName,QLabel#ocrStatus{font-size:16px;font-weight:600;}
QLabel#featureName{font-size:20px;font-weight:600;}
QLabel#pageTitle{font-size:26px;font-weight:700;}
QLabel#workspaceActionTitle{font-size:15px;font-weight:600;}
QLabel#workspaceHeading{font-size:26px;font-weight:700;color:{{captureHeading}};}
QLabel#workspaceCaption{font-size:13px;color:{{captureCaption}};}
QFrame#workspaceSurface,QFrame#whiteCard,QFrame#pluginItem{
    background:{{cardFill}};border:0;border-radius:{{rCard}};
}
QLabel#workspaceField{font-size:14px;font-weight:600;}
QLabel#recordClock{font-family:"Consolas";font-size:19px;font-weight:600;}
QFrame#recordStatusInset,QFrame#alarmQueue{background:{{cardInset}};border:0;border-radius:{{rControl}};}
QWidget[deskWorkspace="true"] QPushButton:focus{border:1px solid {{link}};}
QLabel#muted,QLabel#pathLabel{font-size:13px;color:{{placeholder}};}
QListWidget#memoRecords{border:0;background:transparent;outline:0;}
QFrame#memoFields,QFrame#memoCredentialEntry{background:{{workspaceInset}};border:1px solid {{divider}};border-radius:{{rControl}};}
QPushButton#memoRemoveCredential{padding:2px 8px;min-height:22px;}
QPushButton#memoFilter,QPushButton#memoIconButton,QPushButton#memoDeleteSelected{background:transparent;padding:5px 8px;border:1px solid transparent;}
QPushButton#memoFilter:checked{background:{{accentChip}};color:{{link}};}
QPushButton#memoFilter:hover,QPushButton#memoIconButton:hover,QPushButton#memoDeleteSelected:hover{background:{{controlHover}};}
QPushButton#memoFilter:focus,QPushButton#memoIconButton:focus,QPushButton#memoDeleteSelected:focus{border-color:{{link}};}
QDialog[memoRole="memoEditor"] QLineEdit,QDialog[memoRole="memoEditor"] QPlainTextEdit{
    background:palette(base);border-color:{{divider}};
}
QDialog[memoRole="memoEditor"] QLineEdit:focus,QDialog[memoRole="memoEditor"] QPlainTextEdit:focus{border-color:{{link}};}
QLabel#memoStatus{color:{{link}};font-size:13px;}
QLabel#memoError,QLabel#memoTitleError{color:{{dangerInk}};font-size:13px;}
QLabel#memoDetailTitle{font-size:17px;font-weight:650;}
QFrame#pinnedWindowRow{background:transparent;border:0;}
QToolButton#unpinWindow{background:transparent;border:1px solid transparent;border-radius:6px;padding:0;}
QToolButton#unpinWindow:hover,QToolButton#unpinWindow:pressed{background:{{controlHover}};}
QToolButton#unpinWindow:focus{border-color:{{link}};}
QFrame#alarmNext{background:transparent;border:0;}
QFrame#alarmRow{background:{{emptySurface}};border:0;border-radius:{{rControl}};}
QWidget[deskWorkspace="true"] QFrame#alarmRow{background:transparent;}
QLabel#alarmCount{color:{{placeholder}};font-size:13px;}
QPushButton#alarmPreset{font-size:13px;background:{{workspaceInset}};padding:4px 10px;}
QPushButton#alarmPreset:hover{background:{{controlHover}};}
QLabel#alarmKicker{color:{{link}};font-size:13px;font-weight:600;}
QLabel#alarmDigits{font-family:"Consolas";font-size:26px;font-weight:600;}
QLabel#alarmRowName{font-size:14px;font-weight:600;}
QLabel#alarmArrivalName{font-size:16px;font-weight:600;}
QLabel#alarmError{color:{{dangerInk}};}
QPushButton#alarmCancel{background:transparent;padding:4px 9px;min-height:24px;font-size:13px;}
QPushButton#alarmCancel:hover{background:{{controlHover}};}
QPushButton#alarmCancel:pressed{background:{{controlPressed}};}
QSpinBox[alarmPart="true"]{font-family:"Consolas";font-size:19px;font-weight:600;padding:3px 28px 3px 6px;}
QSpinBox[alarmPart="true"]::up-button,QSpinBox[alarmPart="true"]::down-button{
    subcontrol-origin:border;width:23px;background:{{control}};border-left:1px solid {{divider}};
}
QSpinBox[alarmPart="true"]::up-button{subcontrol-position:top right;border-top-right-radius:7px;margin:1px 1px 0 0;}
QSpinBox[alarmPart="true"]::down-button{subcontrol-position:bottom right;border-bottom-right-radius:7px;margin:0 1px 1px 0;}
QSpinBox[alarmPart="true"]::up-button:hover,QSpinBox[alarmPart="true"]::down-button:hover{background:{{controlHover}};}
QSpinBox[alarmPart="true"]::up-button:pressed,QSpinBox[alarmPart="true"]::down-button:pressed{background:{{controlPressed}};}
QSpinBox[alarmPart="true"]::up-arrow,QSpinBox[alarmPart="true"]::down-arrow{image:none;width:0px;height:0px;}
QPushButton[toolboxAction="true"]{min-height:28px;}
QTabBar#alarmMode::tab{background:transparent;color:{{placeholder}};border:0;border-radius:{{rControl}};
    min-height:32px;min-width:76px;padding:0 12px;font-size:14px;font-weight:600;}
QTabBar#alarmMode::tab:!selected:hover{background:{{controlHover}};}
QTabBar#alarmMode::tab:selected{background:{{accentChip}};color:{{text}};}
QLabel#metricDetail{font-size:12px;color:{{placeholder}};}
QLabel#keycap{font-family:"Consolas";font-size:12px;color:{{keycapInk}};background:{{keycapSurface}};border:1px solid {{keycapBorder}};border-radius:{{rChip}};padding:3px 7px;}
QLabel#metricValue{font-family:"Segoe UI";font-size:34px;font-weight:600;}
QLabel#speedValue{font-family:"Segoe UI";font-size:17px;font-weight:600;}
QPushButton,QToolButton,QCheckBox,QRadioButton{border:0;outline:0;}
QPushButton{background:{{control}};color:{{text}};border-radius:{{rControl}};padding:6px 12px;min-height:20px;font-size:14px;}
QPushButton:enabled:hover,QPushButton:enabled:pressed,QPushButton:checked{background:{{controlHover}};}
QPushButton:disabled{color:{{disabledInk}};background:transparent;}
QPushButton#accent:enabled{color:{{accentInk}};background:{{accentGradient}};}
QPushButton#accent:enabled:hover{background:{{accentGradient}};}
QPushButton#accent:enabled:pressed{background:{{accentPressed}};}
QPushButton#accent:disabled{color:{{disabledInk}};background:transparent;}
QPushButton[destructive="true"]{color:{{dangerInk}};}
QToolButton{background:transparent;border-radius:7px;}
QToolButton#pluginIcon{border-radius:12px;}
QToolButton#pluginIcon:hover,QToolButton#pluginIcon:pressed,
QPushButton#pluginDetail:enabled:hover,QPushButton#pluginDetail:enabled:pressed{background:{{controlHover}};}
QLineEdit#pluginSearch,QPushButton#pluginReload{padding:6px 12px;min-height:26px;max-height:26px;}
QPushButton#pluginCardTarget{background:transparent;border:0;border-radius:{{rCard}};padding:0;}
QPushButton#pluginCardTarget:focus{background:{{cardFocus}};}
QPushButton#pluginCardTarget:enabled:pressed{background:{{cardPressed}};}
QPushButton#pluginDetail{padding:4px 8px;min-height:28px;max-height:28px;}
QPushButton#pluginDetail:enabled{color:{{link}};}
QFrame#pluginDrawer{background:{{window}};border:0;border-radius:{{rCard}};}
QFrame#pluginDrawer QPushButton{min-height:28px;}
QPushButton#pluginDrawerScrim,QPushButton#pluginDrawerScrim:hover,QPushButton#pluginDrawerScrim:pressed{background:{{scrim}};border:0;border-radius:12px;}
QFrame#updateStatusPanel{background:{{control}};border:0;border-radius:{{rControl}};}
QLabel#updateStatus,QLabel#updatePercent{font-size:14px;color:{{text}};}
QLabel#updateWarning{background:{{warnSurface}};color:{{warnInk}};border:1px solid {{warnBorder}};border-radius:{{rControl}};padding:8px 12px;font-size:13px;}
QFrame#workspaceDivider,QFrame#updateDivider,QFrame#pluginDivider,QFrame#deskToolBarDivider{background:{{divider}};border:0;}
QPushButton[updateAction="true"]{min-height:30px;}
QProgressBar#updateProgress{background:{{divider}};border:0;border-radius:3px;}
QProgressBar#updateProgress::chunk,QSlider::sub-page:horizontal{background:{{highlight}};}
QSlider::groove:horizontal{height:4px;background:{{divider}};border-radius:2px;}
QSlider::handle:horizontal{background:{{knob}};border:2px solid {{highlight}};width:11px;margin:-5px 0;border-radius:7px;}
QPushButton#workspaceAction{padding:0;min-height:64px;background:{{cardFill}};border:0;border-radius:{{rCard}};}
QPushButton#workspaceAction[primaryAction="true"]{background:{{primaryCard}};}
QPushButton#workspaceAction:enabled:hover{background:{{cardHover}};}
QPushButton#workspaceAction[primaryAction="true"]:enabled:hover{background:{{primaryCardHover}};}
QPushButton#workspaceAction:enabled:pressed,QPushButton#workspaceAction[primaryAction="true"]:enabled:pressed{background:{{cardPressed}};}
QWidget[deskWorkspace="true"] QPushButton#workspaceAction:focus,
QWidget[deskWorkspace="true"] QPushButton#workspaceAction[primaryAction="true"]:focus{background:{{cardFocus}};border:0;}
QPushButton#workspaceAction:disabled,QPushButton#workspaceAction[primaryAction="true"]:disabled{background:{{cardDisabled}};}
QPushButton#workspaceAction QLabel#muted,QPushButton#workspaceAction QLabel#keycap{color:{{cardCaption}};}
QPushButton#workspaceAction QLabel:disabled{color:{{disabledInk}};}
QPushButton#workspaceAction QLabel#keycap{background:{{workspaceInset}};border:0;font-size:11px;padding:2px 5px;}
QToolButton#folderShortcut,QToolButton#lockWindow,QToolButton#windowControl,QToolButton#closeWindow{border-radius:6px;}
QToolButton#folderShortcut:pressed,QToolButton#lockWindow:pressed,QToolButton#windowControl:pressed{background:{{controlPressed}};}
QToolButton#closeWindow:pressed{background:{{closePressed}};}
QToolButton#updateShortcut{background:{{control}};color:{{link}};border:1px solid transparent;border-radius:6px;padding:0 7px;font-size:13px;}
QToolButton#updateShortcut:enabled:hover{background:{{controlHover}};}
QToolButton#updateShortcut:enabled:pressed{background:{{controlPressed}};}
QToolButton#updateShortcut:focus{border-color:{{link}};}
QToolButton#updateShortcut:disabled{color:{{text}};}
QToolButton#level{color:{{placeholder}};background:{{control}};border-radius:7px;padding:4px 0;font-size:12px;}
QToolButton#level:checked{background:{{controlHover}};color:{{link}};font-weight:700;}
QScrollArea{border:0;background:transparent;}
QScrollBar:vertical{width:8px;background:transparent;}
QScrollBar::handle:vertical{min-height:24px;background:{{scrollbar}};border-radius:4px;}
QScrollBar::sub-line:vertical,QScrollBar::add-line:vertical{height:0;}
QScrollBar::sub-page:vertical,QScrollBar::add-page:vertical{background:transparent;}
QPushButton#navItem{background:transparent;color:{{navInk}};border:0;border-radius:{{rNav}};min-height:44px;padding:0 12px;text-align:left;font-size:14px;}
QPushButton#navItem:enabled:hover:!checked:!pressed{background:{{navHover}};}
QPushButton#navItem:checked{background:{{navChecked}};color:{{link}};font-weight:600;}
QPushButton#navItem:pressed{background:{{navPressed}};}
QTabBar[sectionTabs="true"]::tab{background:transparent;color:{{placeholder}};padding:7px 12px;border:0;outline:0;border-radius:7px;}
QTabBar[sectionTabs="true"]::tab:selected{color:{{link}};background:{{controlHover}};font-weight:600;}
QTabBar[sectionTabs="true"]::tab:hover{background:{{controlHover}};}
QTableWidget#pluginResults{background:transparent;border:0;color:{{text}};selection-color:{{text}};selection-background-color:{{controlHover}};font-size:14px;}
QTableWidget#pluginResults::item{padding:2px 6px;border:1px solid transparent;}
QTableWidget#pluginResults::item:selected{background:{{controlHover}};}
QTableWidget#pluginResults::item:focus{border:1px solid {{link}};}
QTableWidget#pluginResults QHeaderView{background:transparent;}
QTableWidget#pluginResults QHeaderView::section{background:transparent;color:{{placeholder}};border:0;padding:4px 6px;font-size:12px;font-weight:600;border-bottom:1px solid {{divider}};}
QFrame#deskToolBar{background:{{base}};border:1px solid {{toolbarBorder}};border-radius:{{rControl}};}
QFrame#deskToolBar QToolButton,QFrame#deskToolBar QPushButton[toolBarAction=true]{background:transparent;color:{{text}};border-radius:7px;}
QFrame#deskToolBar QToolButton:hover,QFrame#deskToolBar QToolButton:pressed,
QFrame#deskToolBar QPushButton[toolBarAction=true]:hover,QFrame#deskToolBar QPushButton[toolBarAction=true]:pressed{background:{{controlHover}};}
QFrame#deskToolBar[deskTransparentControl=true]{background:transparent;border-color:transparent;}
QFrame#deskToolBar[deskTransparentControl=true] QToolButton,
QFrame#deskToolBar[deskTransparentControl=true] QPushButton[toolBarAction=true]{background:transparent;}
QFrame#deskToolBar[deskTransparentControl=true] QToolButton:hover,
QFrame#deskToolBar[deskTransparentControl=true] QPushButton[toolBarAction=true]:hover{background:{{toolbarGhostHover}};}
)");
    const QHash<QString, QString> map{
        {QStringLiteral("{{text}}"), cssColor(t.text)},
        {QStringLiteral("{{placeholder}}"), cssColor(t.placeholder)},
        {QStringLiteral("{{captureHeading}}"), cssColor(theme() == Theme::Classic ? t.bannerMarkA : t.text)},
        {QStringLiteral("{{captureCaption}}"), cssColor(theme() == Theme::Classic ?
            mixColor(t.bannerMarkA, t.bannerMarkB, .4) : t.placeholder)},
        {QStringLiteral("{{cardFill}}"), cssColor(withOpacity(surface, opacity))},
        {QStringLiteral("{{cardCaption}}"), cssColor(mixColor(t.text, t.placeholder, .55))},
        {QStringLiteral("{{cardHover}}"), cssColor(withOpacity(mixColor(surface, t.link, dark ? .055 : .045), qMax(.15, opacity)))},
        {QStringLiteral("{{primaryCard}}"), cssColor(withOpacity(mixColor(surface, t.link, dark ? .065 : .035), opacity))},
        {QStringLiteral("{{primaryCardHover}}"), cssColor(withOpacity(mixColor(surface, t.link, dark ? .11 : .075), qMax(.15, opacity)))},
        {QStringLiteral("{{cardPressed}}"), cssColor(withOpacity(mixColor(surface, t.link, dark ? .15 : .11), qMax(.15, opacity)))},
        {QStringLiteral("{{cardFocus}}"), cssColor(withOpacity(mixColor(surface, t.link, dark ? .23 : .16), qMax(.25, opacity)))},
        {QStringLiteral("{{cardDisabled}}"), cssColor(withOpacity(mixColor(surface, t.window, .35), opacity))},
        {QStringLiteral("{{workspaceInset}}"), cssColor(inset)},
        {QStringLiteral("{{cardInset}}"), cssColor(withOpacity(inset, opacity))},
        {QStringLiteral("{{accentChip}}"), cssColor(t.midlight)},
        {QStringLiteral("{{window}}"), cssColor(t.window)},
        {QStringLiteral("{{base}}"), cssColor(t.base)},
        {QStringLiteral("{{control}}"), cssColor(t.control)},
        {QStringLiteral("{{controlHover}}"), cssColor(t.controlHover)},
        {QStringLiteral("{{controlPressed}}"), cssColor(t.controlPressed)},
        {QStringLiteral("{{disabledInk}}"), cssColor(t.controlDisabledInk)},
        {QStringLiteral("{{link}}"), cssColor(t.link)},
        {QStringLiteral("{{highlight}}"), cssColor(t.highlight)},
        {QStringLiteral("{{emptySurface}}"), cssColor(mixColor(t.base, t.alternateBase, .5))},
        {QStringLiteral("{{border}}"), cssColor(t.surfaceBorder)},
        {QStringLiteral("{{divider}}"), cssColor(t.divider)},
        {QStringLiteral("{{scrollbar}}"), cssColor(t.scrollbar)},
        {QStringLiteral("{{sidebar}}"), cssColor(withOpacity(t.sidebar, backgroundOpacity()))},
        {QStringLiteral("{{sidebarBorder}}"), cssColor(t.sidebarBorder)},
        {QStringLiteral("{{tintAGradient}}"), cssGradient(t.tintA, t.surface)},
        {QStringLiteral("{{tintBGradient}}"), cssGradient(t.tintB, t.surface)},
        {QStringLiteral("{{accentGradient}}"), cssGradient(t.accentFrom, t.accentTo)},
        {QStringLiteral("{{accentPressed}}"), cssColor(t.accentPressed)},
        {QStringLiteral("{{accentInk}}"), cssColor(t.accentInk)},
        {QStringLiteral("{{keycapInk}}"), cssColor(t.keycapInk)},
        {QStringLiteral("{{keycapSurface}}"), cssColor(t.keycapSurface)},
        {QStringLiteral("{{keycapBorder}}"), cssColor(t.keycapBorder)},
        {QStringLiteral("{{dangerInk}}"), cssColor(t.dangerInk)},
        {QStringLiteral("{{knob}}"), cssColor(t.switchKnob)},
        {QStringLiteral("{{closePressed}}"), cssColor(mixColor(t.window, t.closeTint, 0.38))},
        {QStringLiteral("{{scrim}}"), cssColor(dark ? QColor(19, 23, 31, 110) : QColor(33, 54, 81, 62))},
        {QStringLiteral("{{warnSurface}}"), cssColor(mixColor(t.window, t.warn, 0.16))},
        {QStringLiteral("{{warnInk}}"), cssColor(dark ? t.warn.lighter(125) : t.warn.darker(140))},
        {QStringLiteral("{{warnBorder}}"), cssColor(mixColor(t.window, t.warn, 0.42))},
        {QStringLiteral("{{navInk}}"), cssColor(t.placeholder)},
        {QStringLiteral("{{navHover}}"), cssColor(t.alternateBase)},
        {QStringLiteral("{{navChecked}}"), cssColor(t.midlight)},
        {QStringLiteral("{{navPressed}}"), cssColor(t.midlight)},
        {QStringLiteral("{{toolbarBorder}}"), cssColor(t.divider)},
        {QStringLiteral("{{toolbarGhostHover}}"), cssColor(mixColor(t.base, t.link, 0.14))},
        {QStringLiteral("{{rCard}}"), QString::number(t.radiusCard)},
        {QStringLiteral("{{rControl}}"), QString::number(t.radiusControl)},
        {QStringLiteral("{{rChip}}"), QString::number(t.radiusChip)},
        {QStringLiteral("{{rNav}}"), QString::number(t.radiusNav)},
    };
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        style.replace(it.key(), it.value());
    return style;
}
} // namespace

QString stylesheet()
{
    return themedStylesheet() + fieldStylesheet() +
           QStringLiteral("QDialog#longShotPanel{background:transparent;border:0;}");
}
} // namespace PanelStyle
