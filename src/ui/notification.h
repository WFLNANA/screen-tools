#pragma once

#include <QtWidgets>

namespace PanelStyle
{
class Notification final : public QWidget
{
  public:
    enum class Tone { Info, Success, Warning };

    Notification();
    void attachTo(QWidget &topEdge);
    void showMessage(const QString &message, Tone tone = Tone::Info);
    void dismiss();
    void refreshTheme();

  protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

  private:
    QPointer<QWidget> anchor;
    QTimer timeout;
    QVariantAnimation fade;
    QLabel *symbol;
    QLabel *text;
    QPoint origin;
    Tone activeTone = Tone::Info;
    void reposition();
};
} // namespace PanelStyle
