#pragma once

#include <QObject>
#include <memory>

class QSettings;
class QVBoxLayout;

class AlarmPanel final : public QObject
{
  public:
    AlarmPanel(QVBoxLayout &page, QSettings &settings, QObject *parent);
    ~AlarmPanel() override;
    void refreshTheme();

  private:
    struct State;
    std::unique_ptr<State> state;
};
