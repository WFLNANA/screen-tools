#include "memo/memopage.h"
#include "ui/panelstyle.h"

#include <QtWidgets>
#include <QElapsedTimer>
#include <QSettings>
#include <QTemporaryDir>
#include <atomic>
#include <cstdio>

#define CHECK(condition)                                                                                                \
    do                                                                                                                  \
    {                                                                                                                   \
        if (!(condition))                                                                                               \
            qFatal("Check failed at line %d: %s", __LINE__, #condition);                                                 \
    } while (false)

namespace
{
template <typename Predicate> void waitFor(Predicate done, int ms = 2000)
{
    QElapsedTimer time;
    time.start();
    while (!done() && time.elapsed() < ms)
    {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    CHECK(done());
}

QPushButton *button(QWidget &parent, const QString &name)
{
    QCoreApplication::processEvents();
    QStringList visible;
    for (auto *candidate : parent.findChildren<QPushButton *>())
        if (candidate->isVisible())
        {
            if (candidate->text() == name || candidate->accessibleName() == name)
                return candidate;
            visible.append(candidate->text().isEmpty() ? candidate->accessibleName() : candidate->text());
        }
    fprintf(stderr, "Missing visible button: %s. Visible: %s\n",
        name.toUtf8().constData(), visible.join(" | ").toUtf8().constData());
    std::abort();
}

QDialog *memoDialog(QWidget &parent, const QString &role)
{
    for (auto *dialog : parent.findChildren<QDialog *>())
        if (dialog->isVisible() && dialog->property("memoRole").toString() == role)
        {
            CHECK(dialog->objectName() == QStringLiteral("panel"));
            CHECK(dialog->windowFlags().testFlag(Qt::FramelessWindowHint));
            CHECK(dialog->findChild<QFrame *>("workspaceSurface"));
            CHECK(dialog->findChild<QToolButton *>("closeWindow"));
            return dialog;
        }
    return nullptr;
}

void pressKey(QWidget &widget, Qt::Key key)
{
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &release);
    QCoreApplication::processEvents();
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    QTemporaryDir data;
    CHECK(data.isValid());
    QSettings prefs(data.filePath("prefs.ini"), QSettings::IniFormat);
    if (argc == 2 && QByteArray(argv[1]) == "--native-windows")
    {
        const auto file = data.filePath("memo.dat");
        Memo::Vault fixture(file);
        QString error;
        Memo::Record record;
        record.title = "合成测试记录";
        CHECK(fixture.open(error) && fixture.save(record, error));
        fixture.close();
        MemoPage probe(file, prefs, [](WId owner, bool password) {
            return password ? Memo::verifyWindowsPassword(owner) : Memo::verifyWindowsHello(owner);
        });
        PanelStyle::setTheme(false, PanelStyle::Theme::Qinglan);
        probe.setWindowTitle("备忘录 Windows 验证测试");
        probe.setStyleSheet(PanelStyle::stylesheet());
        probe.resize(760, 530);
        probe.show();
        fprintf(stderr, "memo-window=%llu\n", static_cast<unsigned long long>(probe.winId()));
        QTimer::singleShot(35000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    QWidget settingsWindow;
    auto *settingsLayout = new QVBoxLayout(&settingsWindow);
    std::atomic<Memo::Verification> verification{Memo::Verification::Rejected};
    std::atomic_bool usedPassword{false};
    MemoPage page(data.filePath("memo.dat"), prefs, [&](WId, bool password) {
        usedPassword = password;
        return verification.load();
    });
    page.addLockSettings(*settingsLayout);
    auto *toggle = settingsWindow.findChild<QCheckBox *>("memoSettingEnabled");
    auto *method = settingsWindow.findChild<QComboBox *>("memoSettingMethod");
    auto *minutes = settingsWindow.findChild<QSpinBox *>("memoSettingMinutes");
    auto *accessTimer = page.findChild<QTimer *>("memoAccessTimer");
    CHECK(toggle && method && minutes && accessTimer);
    CHECK(toggle->isChecked() && method->currentIndex() == 0 && minutes->value() == 30);
    auto theme = [&](bool dark) {
        PanelStyle::setTheme(dark, PanelStyle::Theme::Qinglan);
        page.setStyleSheet(PanelStyle::stylesheet());
        settingsWindow.setStyleSheet(PanelStyle::stylesheet());
        page.refreshTheme();
    };
    const auto snapshot = [&](QWidget &widget, const char *name) {
        QCoreApplication::processEvents();
        if (argc == 2)
            CHECK(widget.grab().save(QDir(QString::fromLocal8Bit(argv[1])).filePath(name)));
    };
    theme(false);
    page.resize(850, 600);
    page.show();
    QCoreApplication::processEvents();

    auto *search = page.findChild<QLineEdit *>("memoSearch");
    auto *list = page.findChild<QListWidget *>("memoRecords");
    auto *deleteSelected = page.findChild<QPushButton *>("memoDeleteSelected");
    CHECK(search && list && search->isVisible() && list->count() == 0);
    CHECK(deleteSelected && !deleteSelected->isVisible());
    CHECK(!QFileInfo::exists(data.filePath("memo.dat")));
    page.lock();
    CHECK(search->isVisible());

    const auto newRecord = [&] {
        button(page, "新建记录")->click();
        auto *dialog = memoDialog(page, "memoEditor");
        CHECK(dialog && dialog->isVisible());
        return dialog;
    };
    auto *dialog = newRecord();
    auto *recordTitle = dialog->findChild<QLineEdit *>("memoRecordTitle");
    auto *recordLogin = dialog->findChild<QLineEdit *>("memoField_login");
    auto *recordNotes = dialog->findChild<QPlainTextEdit *>("memoRecordNotes");
    auto *newPassword = dialog->findChild<QLineEdit *>("memoField_password");
    auto *credentialScroll = dialog->findChild<QScrollArea *>("memoCredentialScroll");
    CHECK(credentialScroll && credentialScroll->isAncestorOf(recordLogin) && credentialScroll->isAncestorOf(newPassword));
    CHECK(!credentialScroll->isAncestorOf(recordTitle) && !credentialScroll->isAncestorOf(recordNotes));
    CHECK(!credentialScroll->isAncestorOf(button(*dialog, "保存记录")));
    CHECK(recordTitle && !recordTitle->placeholderText().isEmpty());
    CHECK(recordLogin && !recordLogin->placeholderText().isEmpty());
    CHECK(recordNotes && !recordNotes->placeholderText().isEmpty());
    CHECK(newPassword && newPassword->actions().size() == 1 && newPassword->echoMode() == QLineEdit::Password);
    CHECK(!newPassword->placeholderText().isEmpty());
    recordTitle->setFocus();
    pressKey(*recordTitle, Qt::Key_Tab);
    auto *addCredential = button(*dialog, "添加账号");
    CHECK(dialog->focusWidget() == addCredential);
    pressKey(*addCredential, Qt::Key_Tab);
    CHECK(dialog->focusWidget() == recordLogin);
    newPassword->actions().constFirst()->trigger();
    CHECK(newPassword->echoMode() == QLineEdit::Normal);
    newPassword->actions().constFirst()->trigger();
    recordTitle->setFocus();
    PanelStyle::setThemeTransparency(80, 0);
    const auto editorSurface = dialog->grab().toImage();
    const int faceTop = qRound((PanelStyle::panelShadowMargin + 7) * dialog->devicePixelRatioF());
    CHECK(editorSurface.pixelColor(editorSurface.width() / 2, faceTop).alpha() == 255);
    CHECK(editorSurface.pixelColor(0, 0).alpha() < 255);
    snapshot(*dialog, "memo-new-light.png");
    PanelStyle::setThemeTransparency(0, 0);
    button(*dialog, "保存记录")->click();
    auto *titleError = dialog->findChild<QLabel *>("memoTitleError");
    CHECK(titleError && titleError->isVisible() && dialog->focusWidget() == recordTitle);
    dialog->findChild<QLineEdit *>("memoRecordTitle")->setText("虚构云盘");
    CHECK(!titleError->isVisible());
    recordNotes->setPlainText("测试备注");
    recordLogin->setText("account@example.test");
    dialog->findChild<QLineEdit *>("memoField_password")->setText("fake-ui-secret-4128");
    button(*dialog, "添加账号")->click();
    auto logins = dialog->findChildren<QLineEdit *>("memoField_login");
    auto passwords = dialog->findChildren<QLineEdit *>("memoField_password");
    CHECK(logins.size() == 2 && passwords.size() == 2);
    CHECK(logins.first()->echoMode() == QLineEdit::Normal);
    CHECK(!logins.last()->placeholderText().isEmpty() && !passwords.last()->placeholderText().isEmpty());
    logins.last()->setText("second@example.test");
    passwords.last()->setText("fake-ui-secret-7265");
    button(*dialog, "保存记录")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(list->count() == 1);
    CHECK(accessTimer->remainingTime() >= 1799500);
    const auto accounts = page.findChildren<QLabel *>("memoValue_login");
    const auto maskedPasswords = page.findChildren<QLabel *>("memoValue_password");
    CHECK(accounts.size() == 2 && maskedPasswords.size() == 2);
    CHECK(accounts.first()->text() == QStringLiteral("account@example.test"));
    CHECK(accounts.last()->text() == QStringLiteral("second@example.test"));
    CHECK(maskedPasswords.first()->text() == QStringLiteral("••••••••"));
    CHECK(maskedPasswords.last()->text() == QStringLiteral("••••••••"));
    const auto groups = page.findChildren<QFrame *>("memoFields");
    CHECK(groups.size() == 2);
    CHECK(groups.first()->isAncestorOf(accounts.first()) && groups.first()->isAncestorOf(maskedPasswords.first()));
    CHECK(groups.last()->isAncestorOf(accounts.last()) && groups.last()->isAncestorOf(maskedPasswords.last()));
    snapshot(page, "memo-accounts-light.png");
    CHECK(groups.last()->geometry().top() - groups.first()->geometry().bottom() - 1 == PanelStyle::cardGap);
    theme(true);
    snapshot(page, "memo-accounts-dark.png");
    theme(false);
    button(page, "显示密码 2")->click();
    CHECK(maskedPasswords.last()->text() == QStringLiteral("fake-ui-secret-7265"));
    button(page, "显示密码 1")->click();
    CHECK(maskedPasswords.first()->text() == QStringLiteral("fake-ui-secret-4128"));
    CHECK(maskedPasswords.last()->text() == QStringLiteral("••••••••"));
    waitFor([&] { return maskedPasswords.first()->text() == QStringLiteral("••••••••"); }, 16500);
    search->setText("fake-ui-secret");
    CHECK(list->count() == 0);
    search->setText("虚构云盘");
    CHECK(list->count() == 1);
    search->clear();

    button(page, "编辑")->click();
    dialog = memoDialog(page, "memoEditor");
    CHECK(dialog);
    logins = dialog->findChildren<QLineEdit *>("memoField_login");
    CHECK(logins.size() == 2);
    snapshot(*dialog, "memo-editor-accounts-light.png");
    button(*dialog, "移除第 1 组账号密码")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    waitFor([&] { return dialog->findChildren<QLineEdit *>("memoField_login").size() == 1; });
    CHECK(dialog->findChild<QLineEdit *>("memoField_login")->text() == QStringLiteral("second@example.test"));
    button(*dialog, "保存记录")->click();
    waitFor([&] { return !memoDialog(page, "memoEditor"); });
    CHECK(page.findChild<QLabel *>("memoValue_login")->text() == QStringLiteral("second@example.test"));

    button(page, "添加账号")->click();
    auto *entry = page.findChild<QFrame *>("memoCredentialEntry");
    CHECK(entry && entry->isVisible() && !memoDialog(page, "memoEditor"));
    auto *appendedLogin = entry->findChild<QLineEdit *>("memoAddLogin");
    auto *appendedPassword = entry->findChild<QLineEdit *>("memoAddPassword");
    CHECK(appendedLogin && !appendedLogin->placeholderText().isEmpty());
    CHECK(appendedPassword && !appendedPassword->placeholderText().isEmpty());
    CHECK(appendedPassword->echoMode() == QLineEdit::Password);
    button(*entry, "保存账号")->click();
    waitFor([&] { return entry->findChild<QLabel *>("memoError")->isVisible(); });
    appendedLogin->setText("discarded@example.test");
    appendedPassword->setText("discarded-password");
    button(*entry, "取消")->click();
    CHECK(!entry->isVisible() && appendedLogin->text().isEmpty() && appendedPassword->text().isEmpty());
    CHECK(page.findChildren<QLabel *>("memoValue_login").size() == 1);
    button(page, "添加账号")->click();
    appendedLogin->setText("direct@example.test");
    appendedPassword->setText("direct-test-password");
    snapshot(page, "memo-add-account-light.png");
    pressKey(*appendedPassword, Qt::Key_Return);
    CHECK(!memoDialog(page, "memoEditor"));
    waitFor([&] { return page.findChildren<QLabel *>("memoValue_login").size() == 2; });
    const auto updatedAccounts = page.findChildren<QLabel *>("memoValue_login");
    CHECK(updatedAccounts.first()->text() == QStringLiteral("second@example.test"));
    CHECK(updatedAccounts.last()->text() == QStringLiteral("direct@example.test"));
    CHECK(page.findChild<QLabel *>("memoDetailTitle")->text() == QStringLiteral("虚构云盘"));
    CHECK(page.findChild<QLabel *>("memoDetailNotes")->text() == QStringLiteral("测试备注"));
    CHECK(page.findChildren<QLabel *>("memoValue_password").last()->text() == QStringLiteral("••••••••"));
    CHECK(list->count() == 1);
    button(page, "删除账号 2")->click();
    auto *accountConfirmation = memoDialog(page, "memoDeleteAccountDialog");
    CHECK(accountConfirmation);
    button(*accountConfirmation, "取消")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(page.findChildren<QLabel *>("memoValue_login").size() == 2);
    button(page, "删除账号 2")->click();
    accountConfirmation = memoDialog(page, "memoDeleteAccountDialog");
    CHECK(accountConfirmation);
    button(*accountConfirmation, "确认删除")->click();
    waitFor([&] { return page.findChildren<QLabel *>("memoValue_login").size() == 1; });
    CHECK(page.findChild<QLabel *>("memoValue_login")->text() == QStringLiteral("second@example.test"));
    for (auto *filter : page.findChildren<QPushButton *>("memoFilter"))
        CHECK(filter->text() != QStringLiteral("会员卡"));
    button(page, "添加账号")->click();
    entry = page.findChild<QFrame *>("memoCredentialEntry");
    entry->findChild<QLineEdit *>("memoAddPassword")->setText("capture-test-password");
    page.setCaptureActive(true);
    page.setCaptureActive(false);
    CHECK(!entry->isVisible() && entry->findChild<QLineEdit *>("memoAddPassword")->text().isEmpty());

    button(page, "银行卡")->click();
    CHECK(list->count() == 0);
    dialog = newRecord();
    CHECK(dialog->findChild<QLineEdit *>("memoField_number"));
    CHECK(!dialog->findChild<QLineEdit *>("memoField_login"));
    dialog->findChild<QLineEdit *>("memoRecordTitle")->setText("虚构银行卡");
    dialog->findChild<QLineEdit *>("memoField_number")->setText("0000 0000 5526");
    button(*dialog, "保存记录")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(list->count() == 1);
    CHECK(page.findChild<QLabel *>("memoValue_number")->text() == QStringLiteral("•••• 5526"));
    CHECK(!page.findChild<QFrame *>("memoCredentialEntry"));
    button(page, "全部")->click();
    CHECK(list->count() == 2);
    waitFor([&] { return page.findChild<QLabel *>("memoDetailTitle")->isVisible(); });

    theme(true);

    page.resize(490, 600);
    QCoreApplication::processEvents();
    CHECK(list->isVisible());
    pressKey(*list, Qt::Key_Return);
    CHECK(button(page, "返回列表")->isVisible());
    button(page, "返回列表")->click();
    CHECK(list->isVisible());
    CHECK(deleteSelected->isVisible());
    CHECK(!page.findChild<QLabel *>("memoDetailTitle")->isVisible());
    deleteSelected->click();
    auto *confirmation = memoDialog(page, "memoDeleteDialog");
    CHECK(confirmation);
    CHECK(confirmation->findChild<QLabel *>("memoConfirmationText")->text().contains(list->currentItem()->text()));
    snapshot(page, "memo-list-delete-dark.png");
    snapshot(*confirmation, "memo-delete-confirmation-dark.png");
    button(*confirmation, "取消")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(list->count() == 2 && !memoDialog(page, "memoDeleteDialog"));
    auto *previous = list->currentItem();
    auto *other = list->item(1);
    CHECK(other && other != previous);
    auto *recordMenu = list->findChild<QMenu *>("memoRecordMenu");
    CHECK(recordMenu);
    const auto point = list->visualItemRect(other).center();
    const auto globalPoint = list->viewport()->mapToGlobal(point);
    QContextMenuEvent rightClick(QContextMenuEvent::Mouse, point, globalPoint);
    QCoreApplication::sendEvent(list->viewport(), &rightClick);
    CHECK(recordMenu->isVisible() && list->currentItem() == other);
    recordMenu->hide();
    recordMenu->actions().constFirst()->trigger();
    confirmation = memoDialog(page, "memoDeleteDialog");
    CHECK(confirmation &&
        confirmation->findChild<QLabel *>("memoConfirmationText")->text().contains(other->text()));
    button(*confirmation, "取消")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(list->count() == 2);
    list->setCurrentItem(previous);
    page.resize(850, 600);
    QCoreApplication::processEvents();

    dialog = newRecord();
    snapshot(*dialog, "memo-new-dark.png");
    for (int i = 0; i < 14; ++i)
        button(*dialog, "添加账号")->click();
    credentialScroll = dialog->findChild<QScrollArea *>("memoCredentialScroll");
    CHECK(credentialScroll && credentialScroll->verticalScrollBar()->maximum() > 0);
    CHECK(dialog->findChild<QLineEdit *>("memoRecordTitle")->isVisible());
    CHECK(dialog->findChild<QPlainTextEdit *>("memoRecordNotes")->isVisible());
    CHECK(button(*dialog, "保存记录")->isVisible());
    snapshot(*dialog, "memo-editor-accounts-dark.png");
    CHECK(credentialScroll->isAncestorOf(dialog->focusWidget()));
    auto *focusedInput = dialog->focusWidget();
    const auto inputRect = QRect(focusedInput->mapTo(credentialScroll->viewport(), QPoint()), focusedInput->size());
    CHECK(credentialScroll->viewport()->rect().contains(inputRect));
    dialog->findChild<QLineEdit *>("memoRecordTitle")->setText("未保存");
    CHECK(!page.allowCapture());
    CHECK(dialog->findChild<QLineEdit *>("memoRecordTitle")->text() == QStringLiteral("未保存"));
    pressKey(*dialog, Qt::Key_Escape);
    auto *discard = memoDialog(*dialog, "memoDiscardDialog");
    CHECK(discard && discard->isVisible());
    button(*discard, "放弃更改")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(!memoDialog(page, "memoEditor"));
    page.setCaptureActive(true);
    CHECK(!search->isVisible());
    page.setCaptureActive(false);
    CHECK(search->isVisible() && list->count() == 2);
    page.hide();
    page.show();
    CHECK(search->isVisible() && list->count() == 2);
    list->setFocus();
    pressKey(*list, Qt::Key_Delete);
    confirmation = memoDialog(page, "memoDeleteDialog");
    CHECK(confirmation && confirmation->isVisible());
    button(*confirmation, "确认删除")->click();
    CHECK(list->count() == 1);
    button(page, "立即锁定")->click();
    CHECK(!search->isVisible() && list->count() == 0);
    const auto unlockDialog = [&] {
        button(page, "解锁备忘录")->click();
        auto *prompt = memoDialog(page, "memoUnlockDialog");
        CHECK(prompt && prompt->isVisible());
        return prompt;
    };
    auto *prompt = unlockDialog();
    snapshot(*prompt, "memo-windows-dark.png");
    button(*prompt, "继续验证")->click();
    waitFor([&] { return button(*prompt, "继续验证")->isEnabled(); });
    CHECK(!search->isVisible());
    verification = Memo::Verification::Verified;
    button(*prompt, "使用 Windows 密码")->click();
    waitFor([&] { return search->isVisible(); });
    CHECK(usedPassword);
    const auto restoredAccounts = page.findChildren<QLabel *>("memoValue_login");
    CHECK(restoredAccounts.size() == 1);
    CHECK(restoredAccounts.last()->text() == QStringLiteral("second@example.test"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    minutes->setValue(12);
    CHECK(accessTimer->remainingTime() > 710000 && accessTimer->remainingTime() <= 720000);
    method->setCurrentIndex(1);
    auto *setup = memoDialog(page, "memoPasswordSettingsDialog");
    CHECK(setup && setup->isVisible());
    setup->findChild<QLineEdit *>("memoNewPassword")->setText("demo unlock pass");
    setup->findChild<QLineEdit *>("memoConfirmPassword")->setText("wrong");
    button(*setup, "保存密码")->click();
    CHECK(setup->findChild<QLabel *>("memoError")->isVisible());
    setup->findChild<QLineEdit *>("memoConfirmPassword")->setText("demo unlock pass");
    button(*setup, "保存密码")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(method->currentIndex() == 1);
    const auto savedPolicy = Memo::LockPolicy::load(prefs);
    CHECK(savedPolicy.useAppPassword && savedPolicy.minutes == 12 && savedPolicy.enabled);
    CHECK(!prefs.value("memo/lockPolicy").toByteArray().contains("demo unlock pass"));
    accessTimer->start(1);
    waitFor([&] { return !search->isVisible(); });
    CHECK(!toggle->isEnabled());
    theme(false);
    prompt = unlockDialog();
    snapshot(*prompt, "memo-password-light.png");
    auto *unlockPassword = prompt->findChild<QLineEdit *>("memoUnlockPassword");
    CHECK(unlockPassword);
    unlockPassword->setText("wrong");
    button(*prompt, "解锁")->click();
    CHECK(prompt->findChild<QLabel *>("memoError")->isVisible() && !search->isVisible());
    unlockPassword->setText("demo unlock pass");
    button(*prompt, "解锁")->click();
    waitFor([&] { return search->isVisible(); });
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(toggle->isEnabled() && list->count() == 1);
    toggle->setChecked(false);
    page.lock();
    CHECK(search->isVisible() && !accessTimer->isActive() && !Memo::LockPolicy::load(prefs).enabled);
    toggle->setChecked(true);
    CHECK(!search->isVisible());
    prompt = unlockDialog();
    prompt->findChild<QLineEdit *>("memoUnlockPassword")->setText("demo unlock pass");
    button(*prompt, "解锁")->click();
    waitFor([&] { return search->isVisible(); });
    button(page, "删除记录")->click();
    confirmation = memoDialog(page, "memoDeleteDialog");
    CHECK(confirmation && confirmation->isVisible());
    button(*confirmation, "确认删除")->click();
    page.lock();
    CHECK(search->isVisible() && list->count() == 0);

    const auto legacyPath = data.filePath("legacy.dat");
    Memo::Vault legacy(legacyPath);
    Memo::Record saved;
    saved.title = "旧账号";
    saved.fields = {{"platform", "旧平台"}, {"site", "https://example.test"}};
    saved.credentials = {{"old@example.test", "legacy-example-password"}};
    QString error;
    CHECK(legacy.open(error) && legacy.save(saved, error));
    legacy.close();
    QSettings legacyPrefs(data.filePath("legacy.ini"), QSettings::IniFormat);
    Memo::LockPolicy disabled;
    disabled.enabled = false;
    CHECK(disabled.save(legacyPrefs));
    {
        MemoPage oldPage(legacyPath, legacyPrefs, {});
        oldPage.setStyleSheet(PanelStyle::stylesheet());
        oldPage.resize(850, 600);
        oldPage.show();
        button(oldPage, "编辑")->click();
        auto *edit = memoDialog(oldPage, "memoEditor");
        CHECK(edit && edit->findChildren<QLineEdit *>("memoField_login").size() == 1);
        CHECK(!edit->findChild<QLineEdit *>("memoField_platform"));
        CHECK(!edit->findChild<QLineEdit *>("memoField_site"));
        edit->findChild<QPlainTextEdit *>("memoRecordNotes")->setPlainText("新备注");
        button(*edit, "保存记录")->click();
    }
    CHECK(legacy.open(error) && legacy.records().size() == 1);
    const auto &updated = legacy.records().first();
    CHECK(updated.notes == QStringLiteral("新备注"));
    CHECK(updated.fields.value("platform") == saved.fields.value("platform"));
    CHECK(updated.fields.value("site") == saved.fields.value("site"));
    CHECK(updated.credentials == saved.credentials);
    return 0;
}
