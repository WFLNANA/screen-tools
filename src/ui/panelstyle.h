#pragma once
#include <QtWidgets>
#include <functional>

namespace PanelStyle
{
enum class Theme { Classic, Qinglan, Jigui, Moyu, Chenxi };

// Every theme shares one component anatomy: the same radii, the same state rules and the same
// interaction model. A theme only supplies colours, so switching themes never changes layout.
struct ThemeTokens
{
    // Palette roles
    QColor window, base, alternateBase, midlight, text, placeholder, link, highlight, highlightedText;
    // Surfaces and separators
    QColor surface, surfaceBorder, divider, scrollbar, sidebar, sidebarBorder, tintA, tintB;
    // Controls
    QColor control, controlHover, controlPressed, controlDisabledInk;
    QColor keycapInk, keycapSurface, keycapBorder;
    QColor switchOff, switchOn, switchKnob;
    QColor iconInk;
    // Accent
    QColor accentFrom, accentTo, accentPressed, accentInk;
    // Semantics
    QColor ok, warn, danger, dangerSurface, dangerInk, recording;
    // Motion
    QColor hoverTint, closeTint;
    double hoverAlphaButton = 0.13, hoverAlphaRow = 0.17, hoverAlphaMenu = 0.17;
    // Elevation
    int shadowAlpha = 8, shadowAlphaHover = 16;
    // Theme banner
    QColor bannerFrom, bannerMid, bannerTo, bannerMarkA, bannerMarkB;
    // Panel frame
    QColor frameTop, frameBottom, frameRim;
    double frameAlpha = 0.86;
    bool frameAccentLine = false;
    // Charts
    QColor chart[5], chartInactive;
    // Floating overlays: capture editor, selection outline and recording HUD
    QColor hudSurface, hudBorder, hudInk, hudMuted, hudHover, hudPressed, hudAccent;
    QColor hudDangerSurface, hudDangerInk, hudRing, hudBadge, hudBadgeInk;
    QColor selectionInk, selectionRecordingInk, selectionShadow, overlayEdge, overlayBorder;
    QColor overlayBadge, overlayBadgeInk, cursorShadow;
    QColor meterInactive, meterActive;
    // Geometry shared by every theme
    int radiusCard = 14, radiusControl = 8, radiusChip = 5, radiusNav = 8, radiusMenu = 10;
    int radiusPanel = 18, radiusPopup = 12;
    // Component behaviour shared by every theme
    bool pluginTileTint = true;
    bool bannerArtwork = false;
};

const ThemeTokens &tokens();
const ThemeTokens &tokensFor(Theme theme, bool dark, bool softGlow);
QColor cardFill(const ThemeTokens &theme, bool dark);
QString cssColor(const QColor &color);
QString cssGradient(const QColor &from, const QColor &to);

enum class Glyph
{
    Toolbox,
    Screenshot,
    Fullscreen,
    LongShot,
    RegionRecord,
    EntireRecord,
    Video,
    Eye,
    Folder,
    Close,
    Minimize,
    Settings,
    Play,
    Pause,
    Stop,
    Exit,
    Panel,
    Activity,
    Device,
    Network,
    Search,
    Rename,
    TextScan,
    Download,
    Check,
    Refresh,
    Lock,
    Unlock,
    Previous,
    Next,
    Pin,
    Pipette,
    Info,
    Warning,
    Alarm,
    Timer,
    Calendar,
    Memo,
    Key,
    Identity,
    BankCard,
    MemberCard,
    Copy,
    Delete,
    Add,
    EyeOff
};
inline constexpr int iconTileSize = 48;
inline constexpr QRectF iconTileBounds{1, 1, iconTileSize - 2, iconTileSize - 2};
inline constexpr int iconTileRadius = 12;
QIcon icon(Glyph glyph, bool tile = false, QColor ink = {}, QColor background = {}, const QImage &artwork = {});
QPushButton *workspaceAction(Glyph glyph, const QString &name, const QString &detail, const QString &shortcut = {});
QCheckBox *toggle(const QString &name);
bool darkTheme();
Theme theme();
bool softGlow();
QString themeKey(Theme theme);
Theme themeFromKey(const QString &key);
bool motionEnabled();
void installHoverMotion();
void styleTimeEditor(QDateTimeEdit *editor);
void setTheme(bool dark, Theme theme = Theme::Classic, bool softGlow = false);
void setThemeOpacity(int percent);
void setThemeTransparency(int backgroundPercent, int cardPercent);
qreal backgroundOpacity();
inline constexpr auto interfaceFontKey = "ui/fontFamily";
QFont interfaceFont(const QString &family = {});
QString fieldStylesheet();
QString stylesheet();
void styleMenu(QMenu &menu);
inline constexpr int textGap = 4;
inline constexpr int controlGap = 8;
inline constexpr int cardGap = 12;
inline constexpr int cardInset = 16;
inline constexpr int pageInset = 24;
inline constexpr int workspaceInset = 16;
QBoxLayout *adaptiveRow(QVBoxLayout &parent, int horizontalWidth, int spacing = cardGap);
QFrame *surfaceCard();
QVBoxLayout *workspaceSurface(QBoxLayout &parent, int stretch = 0);
void addWorkspaceField(QFormLayout &form, const QString &name, QWidget &field);
QFrame *sectionDivider();
QFrame *toolBar();
void paintFloatingSurface(QPainter &painter, const QRectF &bounds, qreal radius);
inline constexpr QMargins cardShadowMargins{10, 10, 10, 13};
constexpr int panelShadowMargin = 14;
void roundWindow(QWidget &widget, int radius);
void enablePanelResize(QWidget &widget);
bool panelResizeEvent(QWidget &widget, void *message, qintptr *result);
QScreen *controlScreen(const QWidget &trigger);
QRect controlPopupBounds(const QWidget &anchor, QSize desired, const QScreen &screen);
QComboBox *choiceBox();
QTabBar *sectionTabs();
QWidget *activityIndicator();
void styleDialog(QDialog &dialog);
void information(QWidget *parent, const QString &title, const QString &text,
                 QMessageBox::Icon icon = QMessageBox::Information);
bool confirm(QWidget *parent, const QString &title, const QString &text, const QString &action);

class TitleBar : public QWidget
{
  public:
    explicit TitleBar(QWidget *parent = nullptr, const std::function<void()> &lockScreen = {},
                      const std::function<void()> &openFolder = {});
    void refreshIcons();

  protected:
    void mousePressEvent(QMouseEvent *event) override;
};
class FolderLabel : public QLabel
{
    QString path;
    void updatePath();

  public:
    void setPath(const QString &p);

  protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
};
} // namespace PanelStyle
