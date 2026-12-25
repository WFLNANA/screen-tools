#pragma once

#include <QtWidgets>
#include <QJsonObject>
#include <functional>

class UpdateController final : public QObject
{
  public:
    UpdateController(QSettings &settings, std::function<QString()> restart,
                     std::function<void(const QString &, bool warning)> notify, QObject *parent);
    ~UpdateController() override;
    void addUpdateSettings(QVBoxLayout *layout, QToolButton &button);
    static void acknowledgeStartup();
    static bool restartForUpdate();

  private:
    using Completion = std::function<void(const QJsonObject &)>;
    using Progress = std::function<void(const QJsonObject &)>;
    struct UpdateView
    {
        QLabel *status = nullptr;
        QLabel *version, *notes, *percent;
        QWidget *notesSection, *progressRow, *spinner;
        QPushButton *check, *apply;
        QProgressBar *progress;
    };
    enum class UpdateOperation { Idle, Checking, Downloading, ConfirmingRestart };
    void run(const QStringList &args, Completion done, Progress progress = {});
    QFrame *makeUpdateCard();
    void checkStartupUpdate();
    void checkUpdate(bool automatic = false, bool resumeAction = false);
    void showUpdate(const QJsonObject &response);
    void updateAction();
    void setUpdateOperation(UpdateOperation operation);
    void refreshUpdateButton();
    void setUpdateStatus(const QString &text);

    QSettings &settings;
    std::function<QString()> restart;
    std::function<void(const QString &, bool warning)> notify;
    UpdateView settingsUpdate{};
    QToolButton *updateButton = nullptr;
    UpdateOperation updateOperation = UpdateOperation::Idle;
    QString updateVersion;
    bool updateReady = false;
    int updatePercent = -1;
    QJsonObject pendingUpdate;
};
