#include "network/networkpage.h"
#include "ui/panelstyle.h"
#include <QFile>
#include <cstdio>
#include <stdexcept>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName("DeskToolsTest");
    app.setApplicationName("NetworkPage");
    app.setStyle("Fusion");
    app.setFont(QFont("Microsoft YaHei UI", 10));
    for (const auto *name : {":/network/networkprobe.ps1", ":/network/networkchange.ps1"})
    {
        QFile script(QString::fromLatin1(name));
        if (!script.open(QIODevice::ReadOnly) || script.size() == 0)
        {
            fprintf(stderr, "missing embedded network script: %s\n", name);
            return 1;
        }
    }
    NetworkPage page;
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(648, 430);
    page.show();
    auto find = [&](QString name) {
        for (auto *b : page.findChildren<QPushButton *>())
            if (b->text() == name)
                return b;
        throw std::runtime_error("missing network action");
    };
    auto wait = [&](auto predicate, int timeout) {
        QElapsedTimer clock;
        clock.start();
        do
        {
            app.processEvents(QEventLoop::AllEvents, 50);
            if (predicate())
                return;
            QThread::msleep(20);
        } while (clock.elapsed() < timeout);
        throw std::runtime_error("action timed out");
    };
    auto contains = [&](QString text) {
        for (auto *l : page.findChildren<QLabel *>())
            if (l->text().contains(text))
                return true;
        return false;
    };
    auto *tabs = page.findChild<QTabBar *>("networkTabs");
    if (!tabs || tabs->count() != 2 || tabs->tabText(0) != "网络修复" || tabs->tabText(1) != "DNS 选优")
    {
        fprintf(stderr, "unexpected network pages\n");
        return 1;
    }
    auto checkViews = [&] {
        for (bool dark : {false, true})
        {
            PanelStyle::setTheme(dark);
            page.setStyleSheet(PanelStyle::stylesheet());
            for (int id = 0; id < tabs->count(); ++id)
            {
                tabs->setCurrentIndex(id);
                for (const auto &size : {QSize(565, 388), QSize(738, 462)})
                {
                    page.resize(size);
                    app.processEvents();
                    if (page.widget()->width() > page.viewport()->width())
                        throw std::runtime_error("page wider than viewport");
                    for (auto *frame : page.findChildren<QFrame *>("whiteCard"))
                    {
                        if (!frame->isVisibleTo(&page)) continue;
                        const auto bounds = frame->graphicsEffect()->boundingRectFor(frame->rect())
                                                .translated(frame->pos());
                        if (!QRectF(frame->parentWidget()->rect()).contains(bounds))
                            throw std::runtime_error("card shadow clipped by network view");
                    }
                    if (id == 0 && size.width() == 738)
                    {
                        auto *frame = page.findChild<QStackedWidget *>()->currentWidget()->findChild<QFrame *>("whiteCard");
                        auto *effect = frame->graphicsEffect();
                        QRect rect(frame->mapTo(&page, QPoint()),frame->size());
                        const QList<QPoint> edges{{rect.left()-2,rect.center().y()}, {rect.right()+2,rect.center().y()},
                                                  {rect.center().x(),rect.top()-2}, {rect.center().x(),rect.bottom()+2}};
                        QEnterEvent enter(QPointF(10,10),frame->mapTo(&page,QPoint(10,10)),
                                          frame->mapToGlobal(QPoint(10,10)));
                        QApplication::sendEvent(frame,&enter);
                        QEventLoop loop;
                        QTimer::singleShot(220,&loop,&QEventLoop::quit);
                        loop.exec();
                        auto shaded = page.grab().toImage();
                        effect->setEnabled(false);
                        auto plain = page.grab().toImage();
                        effect->setEnabled(true);
                        QEvent leave(QEvent::Leave);
                        QApplication::sendEvent(frame,&leave);
                        for (auto point : edges)
                        {
                            point = point * shaded.devicePixelRatio();
                            if (shaded.pixel(point) == plain.pixel(point))
                                throw std::runtime_error("missing painted shadow edge");
                        }
                    }
                    if (app.arguments().contains("--snapshots") && size.width() == 738)
                    {
                        QPixmap shot(page.size());
                        shot.fill(dark ? QColor("#252c36") : QColor("#f2f7fb"));
                        QPainter painter(&shot);
                        painter.drawPixmap(QPoint(0, 0), page.grab());
                        painter.end();
                        shot.save(QDir::tempPath() +
                                  QString("/DeskTools-network-%1-%2.png").arg(id).arg(dark ? "dark" : "light"));
                    }
                }
            }
        }
    };
    try
    {
        tabs->setFocus(Qt::TabFocusReason);
        QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        QApplication::sendEvent(tabs, &right);
        if (tabs->currentIndex() != 1)
            throw std::runtime_error("keyboard navigation failed");
        tabs->setCurrentIndex(0);
        bool cancelDefault = false;
        QTimer::singleShot(0, &page, [&] {
            if (auto *box = page.findChild<QMessageBox *>())
            {
                cancelDefault = box->defaultButton() && box->defaultButton()->text() == "取消";
                box->reject();
            }
        });
        find("清除 DNS 缓存")->click();
        if (!cancelDefault)
            throw std::runtime_error("network change confirmation missing");
        tabs->setCurrentIndex(1);
        if (find("应用所选 DNS")->isEnabled())
            throw std::runtime_error("untested DNS enabled");
        if (!app.arguments().contains("--live"))
        {
            checkViews();
            return 0;
        }
        tabs->setCurrentIndex(0);
        auto *diag = find("开始诊断");
        diag->click();
        wait([&] { return diag->text() == "重新诊断"; }, 45000);
        if (!contains("系统 HTTPS 连接") || !contains("默认网关") || !contains("诊断完成") || contains("待检测"))
            throw std::runtime_error("diagnostic results missing");
        tabs->setCurrentIndex(1);
        auto *rank = find("开始评测");
        rank->click();
        wait([&] { return rank->text() == "重新评测"; }, 155000);
        if (!find("应用所选 DNS")->isEnabled())
            throw std::runtime_error("no reachable DNS");
        auto *table = page.findChild<QTableWidget *>("dnsResults");
        if (!table || table->selectedItems().isEmpty())
            throw std::runtime_error("no selected DNS row");
        checkViews();
    }
    catch (const std::exception &error)
    {
        fprintf(stderr, "%s\n", error.what());
        for (auto *l : page.findChildren<QLabel *>())
            fprintf(stderr, "%s\n", l->text().toUtf8().constData());
        return 1;
    }
    return 0;
}
