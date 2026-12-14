#pragma once

#include "memoaccess.h"
#include "memovault.h"
#include "memowindows.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QScrollArea>
#include <QTimer>

#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDialog;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSettings;
class QSpinBox;
class QVBoxLayout;
class MemoEditor;
class MemoCredentialEntry;

class MemoPage final : public QScrollArea
{
  public:
    using Verifier = std::function<Memo::Verification(WId, bool)>;

    explicit MemoPage(QSettings &settings, QWidget *parent);
    MemoPage(QString file, QSettings &settings, Verifier verifier, QWidget *parent = nullptr);
    ~MemoPage() override;

    void lock();
    bool allowCapture();
    void setCaptureActive(bool active);
    void refreshTheme();
    void addLockSettings(QVBoxLayout &layout);

  protected:
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    const Memo::Record *currentRecord() const;
    void openUnlockDialog();
    void verifyWindows(bool password);
    void finishVerification(quint64 attempt, Memo::Verification result, bool password);
    bool openVault(bool verified);
    void updateLockedControls(const QString &message = {});
    void updateSettings();
    void savePolicy(Memo::LockPolicy replacement);
    void openPasswordSettings();
    void startAccessWindow();
    void rescheduleLock();
    void expireAccess();
    void populateList();
    void renderDetails();
    void addCredentialEntry(QVBoxLayout &details);
    void updateLayoutMode();
    void editRecord(bool create);
    void deleteRecord(QWidget *opener);
    void hideSensitive();
    QString detailValue(const Memo::Field &field, qsizetype credential) const;
    void toggleValue(const Memo::Field &field, qsizetype credential, QLabel &value, QPushButton &button);
    void copyValue(const Memo::Field &field, qsizetype credential);
    void clearClipboard();
    void showFeedback(const QString &message, bool error = false);

    Memo::Vault vault;
    QSettings &settings;
    Memo::LockPolicy policy;
    const Verifier verifier;
    QElapsedTimer accessWindow;
    QTimer accessTimer, revealTimer, clipboardTimer, feedbackTimer;
    bool open = false, verifying = false, capturing = false, narrow = false, showingDetails = false;
    bool expireAfterEdit = false;
    quint32 clipboardSequence = 0;
    quint64 request = 0;
    int category = -1;
    QUuid selected;
    QWidget *lockedPane = nullptr, *unlockedPane = nullptr;
    QWidget *listCard = nullptr, *detailCard = nullptr;
    QLabel *lockedTitle = nullptr, *lockedDescription = nullptr, *lockedStatus = nullptr;
    QWidget *emptyPane = nullptr;
    QLabel *count = nullptr, *empty = nullptr, *privacy = nullptr, *feedback = nullptr, *accessStatus = nullptr;
    QPushButton *unlock = nullptr, *lockButton = nullptr, *back = nullptr, *add = nullptr;
    QPointer<QDialog> authDialog, passwordDialog;
    QLabel *authMessage = nullptr;
    QPushButton *authContinue = nullptr, *authFallback = nullptr;
    QCheckBox *lockSetting = nullptr;
    QComboBox *methodSetting = nullptr;
    QSpinBox *timeSetting = nullptr;
    QPushButton *authenticateSetting = nullptr, *changePassword = nullptr;
    QLabel *settingsStatus = nullptr;
    QPushButton *clearSearch = nullptr, *addEmpty = nullptr, *deleteSelected = nullptr;
    QLineEdit *search = nullptr;
    QListWidget *records = nullptr;
    QButtonGroup *categories = nullptr;
    QVBoxLayout *detailLayout = nullptr;
    QPointer<MemoEditor> editor;
    QPointer<MemoCredentialEntry> credentialEntry;
    QPointer<QDialog> deleteDialog;
    QPointer<QLabel> revealedValue;
    QPointer<QPushButton> revealButton;
    QString maskedText, revealLabel;
};
