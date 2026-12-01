#pragma once
#include <QtWidgets>

namespace PanelStyle
{
enum class Glyph
{
    Toolbox,
    Screenshot,
    Fullscreen,
    Video,
    Eye,
    Folder,
    Close,
    Minimize,
    Settings,
    Play
};
QIcon icon(Glyph glyph, bool tile = false);
QPushButton *toolCard(Glyph glyph, const QString &name, const QString &detail);
QCheckBox *toggle(const QString &name);
QString stylesheet();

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
