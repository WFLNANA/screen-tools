#pragma once
#include <QtWidgets>

namespace PanelStyle
{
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
    Network
};
QIcon icon(Glyph glyph, bool tile = false, QColor ink = {});
QPushButton *toolCard(Glyph glyph, const QString &name, const QString &detail, bool prominent, const QString &shortcut = {});
QCheckBox *toggle(const QString &name);
bool darkTheme();
bool motionEnabled();
void installHoverMotion();
void styleTimeEditor(QDateTimeEdit *editor);
void setTheme(bool dark);
QString stylesheet();
void styleMenu(QMenu &menu);
QFrame *surfaceCard();
inline constexpr QMargins cardShadowMargins{10, 10, 10, 13};
constexpr int panelShadowMargin = 14;
void roundWindow(QWidget &widget, int radius);
QScreen *controlScreen(const QWidget &trigger);
QRect controlPopupBounds(const QWidget &anchor, QSize desired, const QScreen &screen);
QComboBox *choiceBox();

class TitleBar : public QWidget
{
  public:
    explicit TitleBar(QWidget *parent = nullptr);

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
