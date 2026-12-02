#pragma once

#include <QtWidgets>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>

class QProcess;
class ReleasePage final : public QWidget
{
  public:
    ReleasePage(QSettings &settings, std::function<bool()> restart,
                std::function<void(const QString &)> notify, QWidget *parent = nullptr);
    void activate();
    bool hasOpenPlugins() const { return !openProcesses.isEmpty(); }
    bool canRestart() const { return openProcesses.isEmpty() && !pluginProcess; }
    void addAbout(QVBoxLayout *layout);
    static void acknowledgeStartup();
    static bool restartForUpdate();

  private:
    using Completion = std::function<void(const QJsonObject &)>;
    QProcess *run(const QStringList &args, QLabel *status, QProgressBar *progress, Completion done);
    void refresh(bool online);
    void renderPlugins();
    void pluginAction(const QString &command, const QString &id, const QStringList &extra = {});
    void openPlugin(const QString &id, const QJsonObject &response);
    void checkUpdate(bool automatic = false);
    void showUpdate(const QJsonObject &response);
    void updateAction();
    void message(QLabel *target, const QString &text);
    void setPluginBusy(bool busy, bool canCancel = false);

    QSettings &settings;
    std::function<bool()> restart;
    std::function<void(const QString &)> notify;
    QComboBox *filter = nullptr;
    QLabel *pluginStatus = nullptr;
    QScrollArea *pluginScroll = nullptr;
    QWidget *pluginBody = nullptr;
    QPushButton *reload = nullptr, *cancel = nullptr;
    QProgressBar *pluginProgress = nullptr;
    QLabel *updateStatus = nullptr, *updateDescription = nullptr;
    QPushButton *checkButton = nullptr, *applyButton = nullptr;
    QProgressBar *updateProgress = nullptr;
    QPointer<QProcess> pluginProcess;
    QHash<QString, QProcess *> openProcesses;
    QJsonArray plugins;
    QJsonObject pendingUpdate;
};
