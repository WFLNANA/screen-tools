#include "memo/memopage.h"
#include "ui/panelstyle.h"

#include <QtWidgets>
#include <QElapsedTimer>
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
    std::atomic<Memo::Verification> verification{Memo::Verification::Rejected};
    std::atomic_bool usedPassword{false};
    MemoPage page(data.filePath("memo.dat"), [&](WId, bool password) {
        usedPassword = password;
        return verification.load();
    });
    auto theme = [&](bool dark) {
        PanelStyle::setTheme(dark, PanelStyle::Theme::Qinglan);
        page.setStyleSheet(PanelStyle::stylesheet());
        page.refreshTheme();
    };
    theme(false);
    page.resize(850, 600);
    page.show();
    QCoreApplication::processEvents();

    auto *search = page.findChild<QLineEdit *>("memoSearch");
    auto *list = page.findChild<QListWidget *>("memoRecords");
    CHECK(search && list && !search->isVisible());
    button(page, "解锁备忘录")->click();
    waitFor([&] { return button(page, "解锁备忘录")->isEnabled(); });
    CHECK(!search->isVisible());
    CHECK(!QFileInfo::exists(data.filePath("memo.dat")));
    verification = Memo::Verification::Verified;
    button(page, "使用 Windows 密码")->click();
    waitFor([&] { return search->isVisible(); });
    CHECK(usedPassword);

    const auto newRecord = [&] {
        button(page, "新建记录")->click();
        auto *dialog = page.findChild<QDialog *>("memoEditor");
        CHECK(dialog && dialog->isVisible());
        return dialog;
    };
    auto *dialog = newRecord();
    button(*dialog, "保存记录")->click();
    CHECK(dialog->findChild<QLabel *>("memoError")->isVisible());
    dialog->findChild<QLineEdit *>("memoRecordTitle")->setText("虚构云盘");
    dialog->findChild<QLineEdit *>("memoField_platform")->setText("虚构平台");
    dialog->findChild<QLineEdit *>("memoField_password")->setText("fake-ui-secret-4128");
    button(*dialog, "保存记录")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(list->count() == 1);
    auto *password = page.findChild<QLabel *>("memoValue_password");
    CHECK(password->text() == QStringLiteral("••••••••"));
    button(page, "显示密码")->click();
    CHECK(password->text() == QStringLiteral("fake-ui-secret-4128"));
    waitFor([&] { return password->text() == QStringLiteral("••••••••"); }, 16500);
    search->setText("fake-ui-secret");
    CHECK(list->count() == 0);
    search->setText("虚构平台");
    CHECK(list->count() == 1);
    search->clear();

    button(page, "银行卡")->click();
    CHECK(list->count() == 0);
    dialog = newRecord();
    CHECK(dialog->findChild<QComboBox *>("memoRecordType")->currentText() == QStringLiteral("银行卡"));
    dialog->findChild<QLineEdit *>("memoRecordTitle")->setText("虚构银行卡");
    dialog->findChild<QLineEdit *>("memoField_number")->setText("0000 0000 5526");
    button(*dialog, "保存记录")->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(list->count() == 1);
    CHECK(page.findChild<QLabel *>("memoValue_number")->text() == QStringLiteral("•••• 5526"));
    button(page, "全部")->click();
    CHECK(list->count() == 2);
    waitFor([&] { return page.findChild<QLabel *>("memoDetailTitle")->isVisible(); });
    if (argc == 2)
        CHECK(page.grab().save(QDir(QString::fromLocal8Bit(argv[1])).filePath("memo-light.png")));

    theme(true);
    if (argc == 2)
        CHECK(page.grab().save(QDir(QString::fromLocal8Bit(argv[1])).filePath("memo-dark.png")));

    page.resize(490, 600);
    QCoreApplication::processEvents();
    CHECK(list->isVisible());
    pressKey(*list, Qt::Key_Return);
    CHECK(button(page, "返回列表")->isVisible());
    button(page, "返回列表")->click();
    CHECK(list->isVisible());
    page.resize(850, 600);
    QCoreApplication::processEvents();

    dialog = newRecord();
    dialog->findChild<QLineEdit *>("memoRecordTitle")->setText("未保存");
    CHECK(!page.allowCapture());
    CHECK(dialog->findChild<QLineEdit *>("memoRecordTitle")->text() == QStringLiteral("未保存"));
    pressKey(*dialog, Qt::Key_Escape);
    auto *discard = dialog->findChild<QMessageBox *>();
    CHECK(discard && discard->isVisible());
    page.setCaptureActive(true);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(!search->isVisible());
    CHECK(!button(page, "解锁备忘录")->isEnabled());
    CHECK(!page.findChild<QDialog *>("memoEditor"));
    CHECK(list->count() == 0);
    page.setCaptureActive(false);
    button(page, "解锁备忘录")->click();
    waitFor([&] { return search->isVisible(); });
    CHECK(list->count() == 2);
    button(page, "删除记录")->click();
    auto *confirmation = page.findChild<QMessageBox *>();
    CHECK(confirmation && confirmation->isVisible());
    button(*confirmation, "确认删除")->click();
    CHECK(list->count() == 1);
    button(page, "立即锁定")->click();
    CHECK(!search->isVisible() && list->count() == 0);
    return 0;
}
