#pragma once
#include <QtWidgets>
#include <functional>

namespace PanelStyle
{
enum class Theme { Classic, Qinglan, Jigui };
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
    Warning
};
inline constexpr int iconTileSize = 48;
inline constexpr QRectF iconTileBounds{1, 1, iconTileSize - 2, iconTileSize - 2};
inline constexpr int iconTileRadius = 12;
QIcon icon(Glyph glyph, bool tile = false, QColor ink = {}, QColor background = {}, const QImage &artwork = {});
QPushButton *toolCard(Glyph glyph, const QString &name, const QString &detail, bool prominent, const QString &shortcut = {});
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
QString fieldStylesheet();
QString stylesheet();
void styleMenu(QMenu &menu);
QFrame *surfaceCard();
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
};
} // namespace PanelStyle
