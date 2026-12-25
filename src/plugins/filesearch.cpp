#include "filesearch.h"
#include "ui/panelstyle.h"
#include <QDesktopServices>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QShortcut>
#include <QStandardPaths>
#include <algorithm>
#include <atomic>
#include <memory>
#include <windows.h>

namespace
{
using PanelStyle::Glyph;

class SearchPanel final : public QWidget
{
  public:
    QVBoxLayout *content;

    SearchPanel(const QString &title, Glyph glyph)
    {
        setWindowTitle(title);
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
        setObjectName("panel");
        setStyleSheet(PanelStyle::stylesheet());
        PanelStyle::roundWindow(*this, 19);
        setMinimumSize(720, 420);
        resize(QSize(930, 552).boundedTo(screen()->availableGeometry().size()));

        auto *shell = new QVBoxLayout(this);
        constexpr int shadow = PanelStyle::panelShadowMargin;
        shell->setContentsMargins(shadow, shadow, shadow, shadow);
        shell->setSpacing(0);
        auto *bar = new PanelStyle::TitleBar;
        bar->setFixedHeight(68);
        auto *header = static_cast<QHBoxLayout *>(bar->layout());
        header->setContentsMargins(22, 0, 16, 0);
        auto *mark = new QLabel;
        mark->setPixmap(PanelStyle::icon(glyph, true).pixmap(QSize(30, 30), devicePixelRatioF()));
        auto *heading = new QLabel(title);
        heading->setObjectName("pluginHeading");
        for (auto *part : {mark, heading})
            part->setAttribute(Qt::WA_TransparentForMouseEvents);
        header->insertWidget(0, mark);
        header->insertSpacing(1, 10);
        header->insertWidget(2, heading);
        shell->addWidget(bar);
        content = new QVBoxLayout;
        content->setContentsMargins(22, 0, 22, 20);
        content->setSpacing(12);
        shell->addLayout(content, 1);
        PanelStyle::enablePanelResize(*this);
    }

  protected:
    bool nativeEvent(const QByteArray &kind, void *message, qintptr *result) override
    {
        return PanelStyle::panelResizeEvent(*this, message, result) || QWidget::nativeEvent(kind, message, result);
    }
};

class SearchSettingsDialog final : public QDialog
{
  public:
    using QDialog::QDialog;

  protected:
    bool nativeEvent(const QByteArray &kind, void *message, qintptr *result) override
    {
        return PanelStyle::panelResizeEvent(*this, message, result) || QDialog::nativeEvent(kind, message, result);
    }
};

QHBoxLayout *toolbar(SearchPanel &panel)
{
    auto *card = PanelStyle::surfaceCard();
    panel.content->addWidget(card);
    auto *row = new QHBoxLayout(card);
    row->setContentsMargins(16, 12, 16, 12);
    row->setSpacing(8);
    return row;
}

QPushButton *button(QHBoxLayout *row, const QString &caption, bool primary = false)
{
    auto *control = new QPushButton(caption);
    if (primary)
        control->setObjectName("accent");
    control->setCursor(Qt::PointingHandCursor);
    row->addWidget(control);
    return control;
}

QLineEdit *field(QHBoxLayout *row, const QString &caption, int stretch = 1)
{
    auto *label = new QLabel(caption);
    auto *edit = new QLineEdit;
    edit->setProperty("searchField", true);
    edit->setAccessibleName(caption);
    label->setBuddy(edit);
    row->addWidget(label);
    row->addWidget(edit, stretch);
    return edit;
}

struct Results
{
    QTableWidget *table;
    QLabel *status;
    QWidget *spinner;
    QHBoxLayout *feedback;
};

Results results(SearchPanel &panel, const QStringList &columns, const QString &empty)
{
    auto *card = PanelStyle::surfaceCard();
    panel.content->addWidget(card, 1);
    auto *content = new QVBoxLayout(card);
    content->setContentsMargins(16, 12, 16, 12);
    content->setSpacing(5);
    auto *table = new QTableWidget(0, columns.size());
    table->setObjectName("pluginResults");
    table->setAccessibleName("文件列表");
    table->setHorizontalHeaderLabels(columns);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->setColumnWidth(0, 216);
    if (columns.size() == 3)
        table->setColumnWidth(1, 216);
    table->verticalHeader()->hide();
    table->setIconSize({40,27});
    table->verticalHeader()->setDefaultSectionSize(46);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setShowGrid(false);
    content->addWidget(table, 1);
    auto *feedback = new QHBoxLayout;
    auto *spinner = PanelStyle::activityIndicator();
    spinner->hide();
    feedback->addWidget(spinner);
    auto *status = new QLabel(empty);
    status->setObjectName("muted");
    status->setWordWrap(true);
    feedback->addWidget(status, 1);
    content->addLayout(feedback);
    return {table, status, spinner, feedback};
}

void cell(QTableWidget *table, int row, int column, const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    if (column == 0)
    {
        const auto suffix = QFileInfo(text).suffix().toUpper();
        if (!suffix.isEmpty() && suffix.size() <= 4)
        {
            const auto &theme = PanelStyle::tokens();
            const QColor ink = QStringList{"JPG","PNG","JPEG","BMP"}.contains(suffix)
                ? theme.ok : QStringList{"MP4","MKV","AVI"}.contains(suffix) ? theme.chart[2] : theme.link;
            QPixmap badge(80,54);
            badge.fill(Qt::transparent);
            QPainter p(&badge);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            auto fill = ink;
            fill.setAlpha(34);
            p.setBrush(fill);
            p.drawRoundedRect(badge.rect(),12,12);
            auto font = table->font();
            font.setPixelSize(20);
            font.setBold(true);
            p.setFont(font);
            p.setPen(ink);
            p.drawText(badge.rect(),Qt::AlignCenter,suffix);
            p.end();
            item->setIcon(QIcon(badge));
        }
    }
    table->setItem(row, column, item);
}

struct FileIndex
{
    QStringList files;
    int skipped = 0;
};

QStringList readDirectories(const QJsonArray &array)
{
    QStringList directories;
    for (const auto &entry : array)
    {
        const auto path = QDir::fromNativeSeparators(entry.toString());
        if (QDir::isAbsolutePath(path))
            directories.append(QDir::cleanPath(path));
    }
    return directories;
}

QStringList readExcludedDirectories(const QString &path, bool &failed)
{
    if (!QFileInfo::exists(path))
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        failed = true;
        return {};
    }
    const auto document = QJsonDocument::fromJson(file.readAll());
    failed = !document.isObject();
    return readDirectories(document.object().value("excludedRoots").toArray());
}

bool saveExcludedDirectories(const QString &path, const QStringList &excluded)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile file(path);
    const auto data = QJsonDocument(QJsonObject{{"excludedRoots", QJsonArray::fromStringList(excluded)}}).toJson();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QStringList directories(QListWidget *list)
{
    QStringList paths;
    for (int row = 0; row < list->count(); ++row)
        paths.append(list->item(row)->data(Qt::UserRole).toString());
    return paths;
}

QListWidget *exclusionEditor(QVBoxLayout *layout, const QStringList &paths)
{
    auto *card = PanelStyle::surfaceCard();
    layout->addWidget(card, 1);
    auto *column = new QVBoxLayout(card);
    auto *heading = new QLabel("自定义排除目录");
    heading->setObjectName("section");
    column->addWidget(heading);
    auto *list = new QListWidget;
    list->setAccessibleName("自定义排除目录");
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    list->setStyleSheet("QListWidget{color:palette(text);background:palette(base);border:1px solid palette(mid);"
                        "border-radius:7px;} QListWidget::item{padding:3px;}");
    column->addWidget(list, 1);
    const auto append = [list](const QString &path) {
        auto *item = new QListWidgetItem(QDir::toNativeSeparators(path), list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(item->text());
    };
    for (const auto &path : paths)
        append(path);
    auto *actions = new QHBoxLayout;
    auto *add = button(actions, "添加目录");
    auto *remove = button(actions, "移除");
    column->addLayout(actions);
    remove->setEnabled(false);
    QObject::connect(list, &QListWidget::currentRowChanged, remove, [remove](int row) { remove->setEnabled(row >= 0); });
    QObject::connect(remove, &QPushButton::clicked, list, [list] { delete list->takeItem(list->currentRow()); });
    QObject::connect(add, &QPushButton::clicked, list, [list, append] {
        const auto selected = QFileDialog::getExistingDirectory(list, "选择排除目录");
        if (selected.isEmpty())
            return;
        const auto path = QDir::cleanPath(selected);
        for (int row = 0; row < list->count(); ++row)
            if (list->item(row)->data(Qt::UserRole).toString().compare(path, Qt::CaseInsensitive) == 0)
            {
                list->setCurrentRow(row);
                return;
            }
        append(path);
        list->setCurrentRow(list->count() - 1);
    });
    return list;
}

bool editExcludedDirectories(QWidget *parent, const QString &path, QStringList &excludedDirectories)
{
    SearchSettingsDialog dialog(parent);
    dialog.setWindowTitle("排除目录");
    dialog.setObjectName("panel");
    PanelStyle::roundWindow(dialog, 16);
    PanelStyle::styleDialog(dialog);
    dialog.setMinimumSize(460, 300);
    dialog.resize(540, 352);
    constexpr int inset = PanelStyle::panelShadowMargin + 18;
    auto *content = new QVBoxLayout(&dialog);
    content->setContentsMargins(inset, inset, inset, inset);
    auto *hint = new QLabel("自动索引本地固定磁盘，默认跳过系统目录和常见开发依赖、缓存目录（如 node_modules、.git、.cache）。");
    hint->setObjectName("muted");
    hint->setWordWrap(true);
    content->addWidget(hint);
    auto *excluded = exclusionEditor(content, excludedDirectories);
    auto *feedback = new QLabel;
    feedback->setObjectName("muted");
    feedback->hide();
    content->addWidget(feedback);
    auto *actions = new QHBoxLayout;
    actions->addStretch();
    auto *cancel = button(actions, "取消");
    auto *save = button(actions, "保存并重建", true);
    content->addLayout(actions);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        auto next = directories(excluded);
        if (!saveExcludedDirectories(path, next))
        {
            feedback->setText("无法保存索引设置，请检查插件数据目录。");
            feedback->show();
            return;
        }
        excludedDirectories = std::move(next);
        dialog.accept();
    });
    PanelStyle::enablePanelResize(dialog);
    return dialog.exec() == QDialog::Accepted;
}

bool underDirectory(const QString &path, const QString &root)
{
    return path.compare(root, Qt::CaseInsensitive) == 0 ||
           path.startsWith(root.endsWith('/') ? root : root + '/', Qt::CaseInsensitive);
}

QStringList fixedDriveRoots()
{
    QStringList roots;
    for (const auto &drive : QDir::drives())
    {
        const auto path = drive.absoluteFilePath();
        const auto nativePath = QDir::toNativeSeparators(path).toStdWString();
        if (GetDriveTypeW(nativePath.c_str()) == DRIVE_FIXED)
            roots.append(path);
    }
    return roots;
}

bool defaultExcludedDirectory(const QString &name, bool atDriveRoot)
{
    static const QSet<QString> systemDirectories = {
        "windows", "windows.old", "program files", "program files (x86)", "programdata", "recovery", "perflogs",
        "msocache", "$winreagent", "config.msi"
    };
    static const QSet<QString> dependenciesAndCaches = {
        "appdata", "$recycle.bin", "system volume information", "node_modules", "bower_components", "vendor",
        "site-packages", ".venv", "venv", "virtualenv", "target", "obj", ".git", ".hg", ".svn",
        "cache", "caches", ".cache", "__pycache__", ".pytest_cache", ".mypy_cache", ".ruff_cache", ".tox", ".nox",
        ".npm", ".pnpm-store", ".yarn", ".gradle", ".next", ".nuxt", ".turbo", ".vite", ".parcel-cache", ".angular"
    };
    const auto key = name.toCaseFolded();
    return dependenciesAndCaches.contains(key) || (atDriveRoot && systemDirectories.contains(key));
}

FileIndex buildIndex(const QStringList &roots, const QStringList &excludedDirectories, const std::atomic_bool &stopped)
{
    FileIndex index;
    QSet<QString> visited;
    QStringList pending = roots;
    while (!pending.isEmpty() && !stopped.load())
    {
        const auto path = pending.takeLast();
        const auto key = path.toCaseFolded();
        if (visited.contains(key) ||
            std::any_of(excludedDirectories.begin(), excludedDirectories.end(),
                        [&](const auto &root) { return underDirectory(path, root); }))
            continue;
        visited.insert(key);
        const QFileInfo folder(path);
        if (!folder.isDir() || !folder.isReadable() || folder.isSymLink() || folder.isJunction())
        {
            ++index.skipped;
            continue;
        }
        const QDir root(path);
        const bool atDriveRoot = root.isRoot();
        QDirIterator entries(root.path(), QDir::Dirs | QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);
        while (!stopped.load() && entries.hasNext())
        {
            entries.next();
            const auto info = entries.fileInfo();
            if (info.isDir())
            {
                if (!info.isSymLink() && !info.isJunction() && !defaultExcludedDirectory(info.fileName(), atDriveRoot))
                    pending.append(info.absoluteFilePath());
            }
            else if (info.isFile())
                index.files.append(info.absoluteFilePath());
        }
    }
    return index;
}

int fileSearch(const QString &dataDir)
{
    SearchPanel panel("文件快速搜索", Glyph::Search);
    auto *controls = toolbar(panel);
    auto *keyword = new QLineEdit;
    keyword->setProperty("searchField", true);
    keyword->setAccessibleName("搜索文件名");
    keyword->setPlaceholderText("搜索文件名，空格分隔多个关键词");
    keyword->setClearButtonEnabled(true);
    controls->addWidget(keyword, 1);
    auto *settingsButton = button(controls, "排除目录");
    auto *rebuildButton = button(controls, "重建索引");
    const auto view = results(panel, {"文件名", "所在位置"}, {});
    auto *openFile = button(view.feedback, "打开文件");
    auto *openFolder = button(view.feedback, "打开目录");
    auto *copyPath = button(view.feedback, "复制路径");

    const auto settingsPath = QDir(dataDir).filePath("search-settings.json");
    bool failed = false;
    auto excludedDirectories = readExcludedDirectories(settingsPath, failed);
    std::shared_ptr<FileIndex> index;
    std::shared_ptr<std::atomic_bool> building, searching;
    QTimer debounce;
    debounce.setSingleShot(true);
    debounce.setInterval(140);
    const auto updateActions = [&] {
        const bool selected = view.table->currentRow() >= 0 && !view.table->selectedItems().isEmpty();
        for (auto *action : {openFile, openFolder, copyPath})
            action->setEnabled(selected);
    };
    const auto resetResults = [&] {
        debounce.stop();
        if (searching)
            searching->store(true);
        searching.reset();
        view.table->setRowCount(0);
        updateActions();
    };
    const auto showResults = [&] {
        if (!index || building)
            return;
        const auto terms = keyword->text().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        auto summary = QString("已索引 %1 个文件").arg(index->files.size());
        if (index->skipped)
            summary += QString(" · 跳过 %1 个无法读取的目录").arg(index->skipped);
        if (terms.isEmpty())
        {
            view.status->setText(summary);
            return;
        }
        constexpr int limit = 2000;
        auto found = std::make_shared<QStringList>();
        searching = std::make_shared<std::atomic_bool>(false);
        view.status->setText("正在搜索…");
        auto *thread = QThread::create([index, terms, found, flag = searching] {
            for (const auto &path : index->files)
            {
                if (flag->load() || found->size() > limit)
                    break;
                const QStringView name = QStringView(path).mid(path.lastIndexOf('/') + 1);
                if (std::all_of(terms.begin(), terms.end(),
                                [&](const auto &term) { return name.contains(term, Qt::CaseInsensitive); }))
                    found->append(path);
            }
        });
        QObject::connect(thread, &QThread::finished, &panel, [&, found, flag = searching, summary] {
            if (searching != flag)
                return;
            searching.reset();
            const auto count = qMin<qsizetype>(found->size(), limit);
            view.table->setUpdatesEnabled(false);
            view.table->setRowCount(count);
            for (int row = 0; row < count; ++row)
            {
                const QFileInfo info(found->at(row));
                cell(view.table, row, 0, info.fileName());
                cell(view.table, row, 1, QDir::toNativeSeparators(info.absolutePath()));
                view.table->item(row, 0)->setData(Qt::UserRole, info.absoluteFilePath());
            }
            view.table->setUpdatesEnabled(true);
            view.status->setText((found->size() > limit ? QString("显示前 %1 项，请缩小搜索范围。").arg(limit)
                                                        : QString("找到 %1 项").arg(count)) + " · " + summary);
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    };
    const auto rebuild = [&] {
        resetResults();
        index.reset();
        if (building)
            building->store(true);
        building = std::make_shared<std::atomic_bool>(false);
        rebuildButton->setText("取消重建");
        rebuildButton->setEnabled(true);
        view.spinner->show();
        view.status->setText("正在索引本地磁盘…");
        auto next = std::make_shared<FileIndex>();
        auto *thread = QThread::create([excludedDirectories, next, flag = building] {
            *next = buildIndex(fixedDriveRoots(), excludedDirectories, *flag);
        });
        QObject::connect(thread, &QThread::finished, &panel, [&, next, flag = building] {
            if (building != flag)
                return;
            building.reset();
            view.spinner->hide();
            rebuildButton->setText("重建索引");
            rebuildButton->setEnabled(true);
            if (flag->load())
                view.status->setText("已取消重建，请重新建立索引。");
            else
            {
                index = next;
                showResults();
            }
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    };
    QObject::connect(settingsButton, &QPushButton::clicked, &panel, [&] {
        if (editExcludedDirectories(&panel, settingsPath, excludedDirectories))
            rebuild();
    });
    QObject::connect(rebuildButton, &QPushButton::clicked, &panel, [&] {
        if (!building)
            rebuild();
        else
        {
            building->store(true);
            rebuildButton->setEnabled(false);
            view.status->setText("正在取消重建…");
        }
    });
    QObject::connect(keyword, &QLineEdit::textChanged, &panel, [&] {
        resetResults();
        if (index)
            debounce.start();
    });
    QObject::connect(&debounce, &QTimer::timeout, &panel, showResults);
    QObject::connect(view.table, &QTableWidget::itemSelectionChanged, &panel, updateActions);
    const auto selectedPath = [&] {
        auto *item = view.table->item(view.table->currentRow(), 0);
        return openFile->isEnabled() && item ? item->data(Qt::UserRole).toString() : QString{};
    };
    const auto open = [&](bool directory) {
        const auto path = selectedPath();
        if (!path.isEmpty() &&
            !QDesktopServices::openUrl(QUrl::fromLocalFile(directory ? QFileInfo(path).absolutePath() : path)))
            view.status->setText("无法打开所选内容。文件有变动时可重建索引。");
    };
    QObject::connect(openFile, &QPushButton::clicked, &panel, [&] { open(false); });
    QObject::connect(openFolder, &QPushButton::clicked, &panel, [&] { open(true); });
    QObject::connect(view.table, &QTableWidget::cellDoubleClicked, &panel, [&] { open(false); });
    const auto copy = [&] {
        const auto path = selectedPath();
        if (!path.isEmpty())
        {
            qApp->clipboard()->setText(QDir::toNativeSeparators(path));
            view.status->setText("已复制文件路径。");
        }
    };
    QObject::connect(copyPath, &QPushButton::clicked, &panel, copy);
    const auto shortcut = [](QWidget *parent, const QKeySequence &keys) {
        auto *key = new QShortcut(keys, parent);
        key->setContext(Qt::WidgetWithChildrenShortcut);
        return key;
    };
    QObject::connect(shortcut(&panel, QKeySequence::Find), &QShortcut::activated, keyword, [keyword] {
        keyword->setFocus();
        keyword->selectAll();
    });
    QObject::connect(shortcut(view.table, QKeySequence::Copy), &QShortcut::activated, &panel, copy);
    QObject::connect(shortcut(view.table, QKeySequence(Qt::Key_Return)), &QShortcut::activated, &panel,
                     [&] { open(false); });
    updateActions();
    keyword->setFocus();
    panel.show();
    if (failed)
    {
        rebuildButton->setEnabled(false);
        view.status->setText("无法读取已保存的排除目录，请重新配置。");
    }
    else
        QTimer::singleShot(0, &panel, rebuild);
    const int result = qApp->exec();
    for (const auto &flag : {building, searching})
        if (flag)
            flag->store(true);
    return result;
}

}

int runFileSearch(bool dark, const QString &dataDir)
{
    PanelStyle::setTheme(dark);
    return fileSearch(dataDir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                                         "/DeskTools/Plugins/file-search/data" : dataDir);
}
