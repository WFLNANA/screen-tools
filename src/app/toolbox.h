#pragma once
#include <QtWidgets>
#include <functional>
#include <memory>

namespace PanelStyle
{
class Notification;
}

class Toolbox final : public QObject
{
  public:
    enum class Tool { PinWindow, PickColor };
    Toolbox(QVBoxLayout *page, QSettings &settings, PanelStyle::Notification &notifications,
            QObject *parent, std::function<void(Tool)> launch);
    ~Toolbox() override;
    bool run(Tool tool);
    void cancelSelection();
    void releasePins();
    void refreshTheme();
    void setShortcuts(const QString &pin, const QString &pick);

  private:
    struct State;
    std::unique_ptr<State> state;
};
