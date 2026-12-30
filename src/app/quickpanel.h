#pragma once
#include "ui/panelstyle.h"

struct SystemSample;

// The title bar stays mounted while switching between the two workspaces.
class QuickPanel final : public QWidget
{
    QWidget *quick = new QWidget;
    QWidget *full = new QWidget;
    PanelStyle::TitleBar *title;
    QPushButton *mode;
    QPushButton *metrics;
    QPushButton *folder;
    QHBoxLayout *dock;
    QList<double> history;
    QHash<QToolButton *, PanelStyle::Glyph> tools;
    QSize expanded;
    bool active = false;

    QString latestMetrics;
    void positionOptions();
    bool eventFilter(QObject *, QEvent *) override;
    void showEvent(QShowEvent *) override;
    void paintEvent(QPaintEvent *) override;

  public:
    enum Action
    {
        Area,
        Entire,
        Long,
        Timed,
        Record,
        FullRecord,
        RecordSettings
    };
    QHash<Action, QPushButton *> actions;
    explicit QuickPanel(QWidget *window, PanelStyle::TitleBar *titleBar);
    QHBoxLayout *content() const;
    QToolButton *addTool(PanelStyle::Glyph glyph, QString name, std::function<void()> trigger);
    QMenu *trayLauncher(std::function<void()> showPanel, std::function<void()> exit);
    void bindFooter(std::function<void()> openDirectory, std::function<void()> system);
    void setFolder(const QString &path);
    void setMonitoring(bool enabled);
    void sample(const SystemSample &sample);
    void refresh();
    void setQuick(bool enabled);
    bool isQuick() const
    {
        return active;
    }
    std::function<void(bool)> switchMode;
};
