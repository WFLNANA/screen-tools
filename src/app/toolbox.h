#pragma once
#include <QtWidgets>
#include <functional>
#include <memory>

class Toolbox final : public QObject
{
  public:
    enum class Tool { PinWindow, PickColor };
    Toolbox(QVBoxLayout *page, QObject *parent, std::function<void(Tool)> launch);
    ~Toolbox() override;
    bool run(Tool tool);
    void cancelSelection();
    void releasePins();
    void refreshTheme();

  private:
    struct State;
    std::unique_ptr<State> state;
};
