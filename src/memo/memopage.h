#pragma once

#include "memovault.h"
#include "memowindows.h"

#include <QPointer>
#include <QScrollArea>
#include <QTimer>

#include <functional>

class QButtonGroup;
class QDialog;
class QLabel;
class QLineEdit;
class QListWidget;
class QMessageBox;
class QPushButton;
class QVBoxLayout;
class MemoEditor;

class MemoPage final : public QScrollArea
{
  public:
    using Verifier = std::function<Memo::Verification(WId, bool)>;

    explicit MemoPage(QWidget *parent);
    MemoPage(QString file, Verifier verifier, QWidget *parent = nullptr);
    ~MemoPage() override;

    void lock();
    bool allowCapture();
    void setCaptureActive(bool active);
    void refreshTheme();

  protected:
    bool eventFilter(QObject *target, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;

  private:
    const Memo::Record *currentRecord() const;
    void verify(bool password);
    void updateLockedControls(const QString &message = {});
    void populateList();
    void renderDetails();
    void updateLayoutMode();
    void editRecord(bool create);
    void deleteRecord();
    void hideSensitive();
    void toggleValue(const Memo::Field &field, QLabel &value, QPushButton &button);
    void copyValue(const Memo::Field &field);
    void clearClipboard();
    void showFeedback(const QString &message, bool error = false);

    Memo::Vault vault;
    const Verifier verifier;
    QTimer idleTimer, revealTimer, clipboardTimer, feedbackTimer;
    bool open = false, verifying = false, capturing = false, narrow = false, showingDetails = false;
    quint32 clipboardSequence = 0;
    quint64 request = 0;
    int category = -1;
    QUuid selected;
    QWidget *lockedPane = nullptr, *unlockedPane = nullptr;
    QWidget *listCard = nullptr, *detailCard = nullptr;
    QLabel *lockedStatus = nullptr, *count = nullptr, *empty = nullptr, *privacy = nullptr, *feedback = nullptr;
    QPushButton *hello = nullptr, *password = nullptr, *back = nullptr, *add = nullptr;
    QPushButton *clearSearch = nullptr, *addEmpty = nullptr;
    QLineEdit *search = nullptr;
    QListWidget *records = nullptr;
    QButtonGroup *categories = nullptr;
    QVBoxLayout *detailLayout = nullptr;
    QPointer<MemoEditor> editor;
    QPointer<QMessageBox> deleteDialog;
    QPointer<QLabel> revealedValue;
    QPointer<QPushButton> revealButton;
    QString maskedText, revealLabel;
};
