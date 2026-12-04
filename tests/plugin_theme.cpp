#include "plugins/releasepage.h"
#include "ui/panelstyle.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void check(bool condition, const char *message)
{
    if (condition)
        return;
    fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
}

static QPushButton *detailsButton(ReleasePage &page, const QString &name)
{
    for (auto *button : page.findChildren<QPushButton *>())
        if (button->accessibleName() == name)
            return button;
    return nullptr;
}

static QColor tileColor(QWidget *tile)
{
    auto image = tile->grab().toImage();
    return image.pixelColor(qRound(30 * image.devicePixelRatio()), qRound(15 * image.devicePixelRatio()));
}

static QColor drawerColor(ReleasePage &page)
{
    auto *drawer = page.findChild<QFrame *>("pluginDrawer");
    for (auto *label : drawer->findChildren<QLabel *>())
    {
        const auto image = label->pixmap().toImage();
        if (!image.isNull())
            return image.pixelColor(image.width() / 2, image.height() / 5);
    }
    check(false, "plugin details have artwork");
    return {};
}

int main(int argc, char **argv)
{
    if (argc >= 2 && std::strcmp(argv[1], "plugins") == 0)
    {
        puts(R"({"ok":true,"plugins":[{"id":"batch-rename","name":"Rename","installed":"1.0.1","canOpen":true},)"
             R"({"id":"file-search","name":"Search","available":"1.0.1"},)"
             R"({"id":"custom","name":"Custom","installed":"1.0.1","iconColor":"#117744","iconBackgroundColor":"#F2DFAA"}]})");
        return 0;
    }

    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setApplicationVersion("1.0.9");
    qputenv("DESKTOOLS_RELEASE_HELPER", QCoreApplication::applicationFilePath().toUtf8());
    QTemporaryDir files;
    check(files.isValid(), "temporary plugin settings");
    QSettings cfg(files.filePath("plugin.ini"), QSettings::IniFormat);
    ReleasePage page(cfg, [] { return false; }, [](const QString &) {}, [] {});
    using PanelStyle::Theme;
    auto applyTheme = [&](Theme theme, bool dark = false) {
        PanelStyle::setTheme(dark, theme);
        page.setStyleSheet(PanelStyle::stylesheet());
        app.processEvents();
    };
    applyTheme(Theme::Jigui);
    page.resize(900, 620);
    page.show();
    page.activate();
    const QString renameDetails = "插件详情 Rename";
    QElapsedTimer wait;
    wait.start();
    while (!detailsButton(page, renameDetails) && wait.elapsed() < 3500)
    {
        app.processEvents();
        QThread::msleep(10);
    }
    auto *details = detailsButton(page, renameDetails);
    check(details, "plugin catalog rendered from fixture helper");
    auto findTile = [&](QPushButton *button) {
        check(button, "plugin details button available");
        auto *tile = button->parentWidget()->findChild<QWidget *>("pluginItemIcon");
        check(tile, "plugin card has artwork");
        return tile;
    };
    auto *installed = findTile(details);
    auto *available = findTile(detailsButton(page, "插件详情 Search"));
    auto *custom = findTile(detailsButton(page, "插件详情 Custom"));
    const auto jigui = tileColor(installed);
    const auto jiguiAvailable = available->grab().toImage();
    const auto customColor = tileColor(custom);

    page.hide();
    applyTheme(Theme::Qinglan);
    page.show();
    check(detailsButton(page, renameDetails) == details, "existing card stays in place across theme switch");
    const auto qinglan = tileColor(installed);
    check(qinglan != jigui, "existing installed plugin icon leaves Jigui colors when switched to Qinglan");
    check(available->grab().toImage() != jiguiAvailable, "available plugin icon leaves Jigui colors");
    check(tileColor(custom) == customColor && customColor == QColor("#F2DFAA"), "authored icon background is preserved");
    details->click();
    const auto qinglanDrawer = drawerColor(page);
    applyTheme(Theme::Qinglan, true);
    check(tileColor(installed) != qinglan && drawerColor(page) != qinglanDrawer, "Qinglan shade updates both card and open drawer");
    applyTheme(Theme::Classic);
    check(tileColor(installed) != jigui && tileColor(installed) != qinglan, "Classic uses its own tile palette");
    applyTheme(Theme::Jigui);
    check(tileColor(installed) == jigui && drawerColor(page) != qinglanDrawer, "returning to Jigui restores icon colors");
    puts("Plugin card and drawer icon colors follow Classic, Qinglan and Jigui.");
}
