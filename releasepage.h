#pragma once

#include <QtWidgets>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>

class QProcess;
class PluginIconButton;
class PluginStateButton;
class ScreenshotOcrDialog;
class ReleasePage final : public QWidget
{
  public:
    ReleasePage(QSettings &settings, std::function<bool()> restart,
                std::function<void(const QString &)> notify, std::function<void()> startScreenshot,
                QWidget *parent = nullptr);
    ~ReleasePage() override;
    void activate();
    bool screenshotOcrAvailable() const { return ocrInstalled; }
    void extractScreenshotText(QImage image, QWidget &owner);
    bool hasOpenPlugins() const { return !openProcesses.isEmpty(); }
    bool canRestart() const { return openProcesses.isEmpty() && !pluginProcess && activePlugin.isEmpty(); }
    void addUpdateSettings(QVBoxLayout *layout);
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
    struct CardControls
    {
        PluginIconButton *icon = nullptr;
        QPushButton *details = nullptr;
        QLabel *text = nullptr;
        PluginStateButton *badge = nullptr;
        QString name;
        QString idleBadge;
        bool canOpen = false;
    };
    QProcess *run(const QStringList &args, Completion done, Progress progress = {});
    void readInstalledScreenshotOcr();
    void refresh();
    void renderPlugins(bool resetScroll = false);
    QWidget *makePluginCard(const QJsonObject &plugin);
    void showPluginDetails(const QJsonObject &plugin);
    void closePluginDetails();
    void confirmUninstall(const QString &id, const QString &name);
    QRect drawerBounds(bool open) const;
    void arrangePluginCards();
    void showPluginActivity(const QString &id, Activity activity);
    void updatePluginControls();
    void updatePluginCard(const QString &id);
    void refreshAfterAction(const QString &id, bool uninstall, const QString &version);
    void pluginAction(const QString &command, const QString &id, const QStringList &extra = {});
    void openPlugin(const QString &id, const QJsonObject &response);
    void verifyScreenshotOcr(ScreenshotOcrDialog *dialog);
    void checkUpdate(bool automatic = false);
    void showUpdate(const QJsonObject &response);
    void updateAction();
    void setUpdateStatus(const QString &text);
    void message(QLabel *target, const QString &text);
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

    QSettings &settings;
    std::function<bool()> restart;
    std::function<void(const QString &)> notify;
    std::function<void()> startScreenshot;
    QWidget *catalogView = nullptr;
    QWidget *drawerLayer = nullptr;
    QFrame *drawer = nullptr;
    QToolButton *drawerClose = nullptr;
    QLabel *drawerIcon = nullptr, *drawerName = nullptr, *drawerVersion = nullptr,
           *drawerDescription = nullptr, *drawerNotes = nullptr, *drawerNotesHeading = nullptr;
    QPushButton *drawerAction = nullptr, *drawerRemove = nullptr;
    QPropertyAnimation *drawerMotion = nullptr;
    QPointer<QWidget> previousDrawerFocus;
    QJsonObject drawerPlugin;
    bool drawerOpen = false;
    QTabBar *filter = nullptr;
    QLineEdit *search = nullptr;
    QLabel *pluginCount = nullptr;
    QLabel *catalogStatus = nullptr;
    QWidget *catalogSpinner = nullptr, *initialSpinner = nullptr;
    QScrollArea *pluginScroll = nullptr;
    QWidget *pluginBody = nullptr;
    QGridLayout *pluginGrid = nullptr;
    QList<QWidget *> pluginCards;
    QWidget *emptyState = nullptr;
    QLabel *emptyTitle = nullptr, *emptyDetail = nullptr;
    QPushButton *emptyAction = nullptr;
    bool hasCatalog = false, catalogUnavailable = false, catalogLoading = false;
    bool ocrInstalled = false;
    int pluginColumns = 0;
    QPushButton *reload = nullptr;
    QLabel *updateStatus = nullptr, *updateNotes = nullptr, *updateWarning = nullptr, *updatePercent = nullptr;
    QWidget *updateNotesSection = nullptr, *updateProgressRow = nullptr;
    QPushButton *checkButton = nullptr, *applyButton = nullptr;
    QProgressBar *updateProgress = nullptr;
    QWidget *updateSpinner = nullptr;
    QPointer<QProcess> pluginProcess;
    QString activePlugin;
    QHash<QString, Activity> activityByPlugin;
    QHash<QString, CardControls> cardControls;
    QHash<QString, QProcess *> openProcesses;
    QJsonArray plugins;
    QJsonObject pendingUpdate;
};
