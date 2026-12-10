#pragma once

#include <QtWidgets>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>

class QProcess;
class PluginIconTile;
class ScreenshotOcrDialog;
class ReleasePage final : public QWidget
{
  public:
    ReleasePage(QSettings &settings, std::function<QString()> restart,
                std::function<void(const QString &, bool warning)> notify, QWidget *parent = nullptr);
    ~ReleasePage() override;
    void activate();
    bool screenshotOcrAvailable() const { return ocrInstalled; }
    void extractScreenshotText(QImage image, QWidget &owner);
    bool hasOpenPlugins() const { return !openProcesses.isEmpty(); }
    bool canRestart() const { return openProcesses.isEmpty() && !pluginProcess && !catalogLoading && activePlugin.isEmpty(); }
    void addUpdateSettings(QVBoxLayout *layout, QToolButton &button);
    static void acknowledgeStartup();
    static bool restartForUpdate();

  private:
    using Completion = std::function<void(const QJsonObject &)>;
    using Progress = std::function<void(const QJsonObject &)>;
    struct Activity
    {
        QString text;
        bool busy = false;
        bool cancel = false;
        int percent = -1;
    };
    struct ItemControls
    {
        PluginIconTile *icon = nullptr;
        QPushButton *primary = nullptr;
        QPushButton *details = nullptr;
        QString state;
        bool canLaunch = false;
    };
    struct PluginSection
    {
        QWidget *container = nullptr;
        QWidget *cards = nullptr;
        QGridLayout *grid = nullptr;
        QLabel *empty = nullptr;
        QList<QWidget *> items;
    };
    struct UpdateView
    {
        QLabel *status = nullptr;
        QLabel *version, *notes, *warning, *percent;
        QWidget *notesSection, *progressRow, *spinner;
        QPushButton *check, *apply;
        QProgressBar *progress;
    };
    enum class UpdateOperation { Idle, Checking, Downloading, ConfirmingRestart };
    QProcess *run(const QStringList &args, Completion done, Progress progress = {});
    void readInstalledScreenshotOcr();
    void refresh();
    void renderPlugins(bool resetScroll = false);
    QWidget *makePluginItem(const QJsonObject &plugin, QWidget *parent);
    void showPluginDetails(const QJsonObject &plugin);
    void closePluginDetails();
    void finishClosingPluginDetails();
    void updateDrawerArtwork();
    void updateDrawerControls();
    void confirmUninstall(const QString &id, const QString &name);
    QRect drawerBounds(bool open) const;
    void arrangePluginItems();
    void showPluginActivity(const QString &id, Activity activity);
    void updatePluginControls();
    void updatePluginItem(const QString &id);
    void refreshAfterAction(const QString &id, bool uninstall, const QString &version);
    bool cancelPluginDownload(const QString &id);
    void pluginAction(const QString &command, const QString &id, const QStringList &extra = {});
    void openPlugin(const QString &id, const QJsonObject &response);
    void verifyScreenshotOcr(ScreenshotOcrDialog *dialog);
    QFrame *makeUpdateCard();
    void checkStartupUpdate();
    void checkUpdate(bool automatic = false, bool resumeAction = false);
    void showUpdate(const QJsonObject &response);
    void updateAction();
    void setUpdateOperation(UpdateOperation operation);
    void refreshUpdateButton();
    void setUpdateStatus(const QString &text);
    void message(QLabel *target, const QString &text);
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

    QSettings &settings;
    std::function<QString()> restart;
    std::function<void(const QString &, bool warning)> notify;
    QWidget *catalogView = nullptr;
    QWidget *drawerLayer = nullptr;
    QFrame *drawer = nullptr;
    QToolButton *drawerClose = nullptr;
    QLabel *drawerIcon = nullptr, *drawerName = nullptr, *drawerMetadata = nullptr,
           *drawerUsage = nullptr, *drawerUsageHeading = nullptr,
           *drawerDescription = nullptr, *drawerDescriptionHeading = nullptr, *drawerNotes = nullptr, *drawerNotesHeading = nullptr,
           *drawerActivity = nullptr;
    QPushButton *drawerAction = nullptr, *drawerRemove = nullptr;
    QWidget *drawerFooter = nullptr;
    QPropertyAnimation *drawerMotion = nullptr;
    QPointer<QWidget> previousDrawerFocus;
    QJsonObject drawerPlugin;
    bool drawerOpen = false;
    QLineEdit *search = nullptr;
    QLabel *pluginCount = nullptr;
    QLabel *catalogStatus = nullptr;
    QWidget *catalogSpinner = nullptr, *initialSpinner = nullptr;
    QScrollArea *pluginScroll = nullptr;
    PluginSection installedSection, uninstalledSection;
    QWidget *emptyState = nullptr;
    QLabel *emptyTitle = nullptr, *emptyDetail = nullptr;
    QPushButton *emptyAction = nullptr;
    bool hasCatalog = false, catalogUnavailable = false, catalogLoading = false;
    bool ocrInstalled = false;
    quint64 pluginRevision = 0;
    int pluginColumns = 0;
    QPushButton *reload = nullptr;
    UpdateView settingsUpdate{};
    QToolButton *updateButton = nullptr;
    UpdateOperation updateOperation = UpdateOperation::Idle;
    QString updateVersion;
    bool updateReady = false;
    int updatePercent = -1;
    QPointer<QProcess> pluginProcess;
    QString activePlugin;
    QHash<QString, Activity> activityByPlugin;
    QHash<QString, ItemControls> itemControls;
    QHash<QString, QProcess *> openProcesses;
    QJsonArray plugins;
    QJsonObject pendingUpdate;
};
