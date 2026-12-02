#include "builtinplugins.h"
#include "panelstyle.h"
#include <QDesktopServices>
#include <QDirIterator>
#include <QDropEvent>
#include <QMimeData>
#include <QRegularExpression>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>

namespace
{
using PanelStyle::Glyph;

class PluginPanel final : public QWidget
{
  public:
    std::function<void(const QList<QUrl> &)> acceptFiles;
    bool writingFiles = false;
    QVBoxLayout *content;

    PluginPanel(const QString &title, Glyph glyph)
    {
        setWindowTitle(title);
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint);
        setObjectName("panel");
        setStyleSheet(PanelStyle::stylesheet());
        PanelStyle::roundWindow(*this, 19);
        setMinimumSize(720, 420);
        resize(816, 532);

        auto *shell = new QVBoxLayout(this);
        constexpr int shadow = PanelStyle::panelShadowMargin;
        shell->setContentsMargins(shadow, shadow, shadow, shadow);
        shell->setSpacing(0);
        auto *titleBar = new PanelStyle::TitleBar;
        const QColor ink = PanelStyle::darkTheme() ? QColor("#d1d1d1") : QColor("#535d69");
        for (auto *button : titleBar->findChildren<QToolButton *>())
            button->setIcon(PanelStyle::icon(button->objectName() == "closeWindow" ? Glyph::Close : Glyph::Minimize,
                                             false, ink));
        shell->addWidget(titleBar);
        content = new QVBoxLayout;
        content->setContentsMargins(20, 0, 20, 4);
        content->setSpacing(12);
        shell->addLayout(content, 1);
        auto *heading = new QHBoxLayout;
        heading->setSpacing(10);
        auto *graphic = new QLabel;
        graphic->setPixmap(PanelStyle::icon(glyph, true).pixmap(QSize(38, 38), devicePixelRatioF()));
        heading->addWidget(graphic);
        auto *text = new QLabel(title);
        text->setObjectName("featureName");
        heading->addWidget(text, 1);
        content->addLayout(heading);
        auto *grip = new QSizeGrip(this);
        shell->addWidget(grip, 0, Qt::AlignRight);
    }

  protected:
    void closeEvent(QCloseEvent *event) override
    {
        if (writingFiles)
            event->ignore();
        else
            QWidget::closeEvent(event);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (acceptFiles && !writingFiles && event->mimeData()->hasUrls())
            event->acceptProposedAction();
    }

    void dropEvent(QDropEvent *event) override
    {
        if (acceptFiles && !writingFiles && event->mimeData()->hasUrls())
        {
            acceptFiles(event->mimeData()->urls());
            event->acceptProposedAction();
        }
    }
};

QHBoxLayout *toolbar(PluginPanel &panel)
{
    auto *card = PanelStyle::surfaceCard();
    panel.content->addWidget(card);
    auto *row = new QHBoxLayout(card);
    row->setContentsMargins(12, 9, 12, 9);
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
};

Results results(PluginPanel &panel, const QStringList &columns, const QString &empty)
{
    auto *card = PanelStyle::surfaceCard();
    panel.content->addWidget(card, 1);
    auto *content = new QVBoxLayout(card);
    content->setContentsMargins(12, 9, 12, 9);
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
    return {table, status, spinner};
}

void cell(QTableWidget *table, int row, int column, const QString &text)
{
    auto *item = new QTableWidgetItem(text);
    item->setToolTip(text);
    table->setItem(row, column, item);
}

int fileSearch()
{
    PluginPanel panel("文件快速搜索", Glyph::Search);
    auto *controls = toolbar(panel);
    auto *choose = button(controls, "选择目录");
    auto *keyword = field(controls, "文件名");
    keyword->setClearButtonEnabled(true);
    auto *search = button(controls, "搜索", true);
    auto *cancel = button(controls, "取消");
    auto *openFile = button(controls, "打开文件");
    auto *openFolder = button(controls, "打开目录");

    auto *pathLabel = new PanelStyle::FolderLabel;
    pathLabel->setObjectName("muted");
    pathLabel->setPath("请选择搜索目录。");
    panel.content->addWidget(pathLabel);
    const auto view = results(panel, {"文件名", "所在位置"}, {});
    QString folder;
    std::shared_ptr<std::atomic_bool> stopped;
    const auto updateButtons = [&] {
        const bool working = bool(stopped);
        search->setEnabled(!working && !folder.isEmpty() && !keyword->text().trimmed().isEmpty());
        choose->setEnabled(!working);
        cancel->setEnabled(working && !stopped->load());
        const bool selected = !working && view.table->currentRow() >= 0;
        openFile->setEnabled(selected);
        openFolder->setEnabled(selected);
    };
    QObject::connect(choose, &QPushButton::clicked, &panel, [&] {
        const auto selected = QFileDialog::getExistingDirectory(&panel, "选择搜索目录", folder);
        if (!selected.isEmpty())
        {
            folder = selected;
            pathLabel->setPath(folder);
            updateButtons();
        }
    });
    QObject::connect(keyword, &QLineEdit::textChanged, &panel, updateButtons);
    QObject::connect(view.table, &QTableWidget::itemSelectionChanged, &panel, updateButtons);
    const auto open = [&](bool directory) {
        if (auto *name = view.table->item(view.table->currentRow(), 0))
        {
            const auto path = name->data(Qt::UserRole).toString();
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory ? QFileInfo(path).absolutePath() : path)))
                view.status->setText("无法打开所选内容。");
        }
    };
    QObject::connect(openFile, &QPushButton::clicked, &panel, [&] { open(false); });
    QObject::connect(openFolder, &QPushButton::clicked, &panel, [&] { open(true); });
    QObject::connect(view.table, &QTableWidget::cellDoubleClicked, &panel, [&] { open(false); });
    QObject::connect(cancel, &QPushButton::clicked, &panel, [&] {
        if (stopped)
            stopped->store(true);
        updateButtons();
    });
    QObject::connect(keyword, &QLineEdit::returnPressed, search, &QPushButton::click);
    QObject::connect(search, &QPushButton::clicked, &panel, [&] {
        constexpr int limit = 2000;
        const auto query = keyword->text().trimmed();
        auto found = std::make_shared<QStringList>();
        stopped = std::make_shared<std::atomic_bool>(false);
        view.table->setRowCount(0);
        view.status->setText("正在搜索…");
        view.spinner->show();
        updateButtons();
        auto *thread = QThread::create([root = folder, query, found, flag = stopped] {
            QDirIterator files(root, QDir::Files | QDir::NoSymLinks | QDir::Hidden, QDirIterator::Subdirectories);
            while (!flag->load() && found->size() < limit && files.hasNext())
            {
                const auto path = files.next();
                if (files.fileName().contains(query, Qt::CaseInsensitive))
                    found->append(path);
            }
        });
        QObject::connect(thread, &QThread::finished, &panel, [&, found] {
            const bool wasCancelled = stopped->load();
            stopped.reset();
            view.spinner->hide();
            if (wasCancelled)
                view.status->setText("搜索已取消。");
            else
            {
                view.table->setUpdatesEnabled(false);
                view.table->setRowCount(found->size());
                for (int index = 0; index < found->size(); ++index)
                {
                    const QFileInfo info(found->at(index));
                    cell(view.table, index, 0, info.fileName());
                    cell(view.table, index, 1, QDir::toNativeSeparators(info.absolutePath()));
                    view.table->item(index, 0)->setData(Qt::UserRole, info.absoluteFilePath());
                }
                view.table->setUpdatesEnabled(true);
                view.status->setText(found->size() == limit ? "已显示前 2000 项。请缩小搜索范围。" :
                                      QString("找到 %1 项。").arg(found->size()));
            }
            updateButtons();
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    });
    updateButtons();
    panel.show();
    const int result = qApp->exec();
    if (stopped)
        stopped->store(true);
    return result;
}

struct RenameRow
{
    QString source, target, status;
    bool ready = false, completed = false;
};

bool validWindowsName(const QString &name)
{
    static const QRegularExpression forbidden(R"([<>:"/\\|?*\x00-\x1f])");
    static const QRegularExpression reserved(
        R"(^(CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])$)", QRegularExpression::CaseInsensitiveOption);
    return !name.isEmpty() && name.size() <= 255 && !name.endsWith('.') && !name.endsWith(' ') &&
           !name.contains(forbidden) && !reserved.match(name.section('.', 0, 0)).hasMatch();
}

int batchRename()
{
    PluginPanel panel("批量重命名", Glyph::Rename);
    auto *actions = toolbar(panel);
    auto *add = button(actions, "添加文件");
    auto *chooseFolder = button(actions, "选择目录");
    auto *clear = button(actions, "清空");
    actions->addStretch();
    auto *apply = button(actions, "执行重命名", true);
    auto *rules = toolbar(panel);
    auto *prefix = field(rules, "前缀");
    auto *find = field(rules, "查找");
    auto *replace = field(rules, "替换为");
    const QString empty = "添加文件、选择目录，或将文件拖入此处。";
    const auto view = results(panel, {"原文件名", "新文件名", "状态"}, empty);
    QHash<QString, QString> files;
    QString lastFolder;
    bool readingFolder = false;
    const auto setBusy = [&](bool busy) {
        actions->parentWidget()->setEnabled(!busy);
        rules->parentWidget()->setEnabled(!busy);
        view.spinner->setVisible(busy);
    };
    const auto preview = [&] {
        QStringList ordered = files.values();
        std::sort(ordered.begin(), ordered.end(), [](const QString &a, const QString &b) {
            return QString::localeAwareCompare(a, b) < 0;
        });
        QList<RenameRow> rows;
        QHash<QString, int> targets;
        for (const auto &path : ordered)
        {
            const QFileInfo info(path);
            auto stem = info.completeBaseName();
            if (!find->text().isEmpty())
                stem.replace(find->text(), replace->text());
            const auto name = prefix->text() + stem +
                              (info.suffix().isEmpty() ? QString{} : "." + info.suffix());
            RenameRow row;
            row.source = path;
            if (!validWindowsName(name))
                row.status = "文件名无效";
            else
            {
                row.target = info.dir().filePath(name);
                ++targets[row.target.toCaseFolded()];
                if (row.target == row.source)
                    row.status = "名称不变";
                else if (!info.isFile())
                    row.status = "原文件已不存在";
                else if (QFileInfo::exists(row.target))
                    row.status = "名称冲突";
                else
                {
                    row.status = "待重命名";
                    row.ready = true;
                }
            }
            rows.append(row);
        }
        for (auto &row : rows)
            if (row.ready && targets.value(row.target.toCaseFolded()) > 1)
            {
                row.status = "名称冲突";
                row.ready = false;
            }
        return rows;
    };
    const auto paintRows = [&](const QList<RenameRow> &rows) {
        view.table->setUpdatesEnabled(false);
        view.table->setRowCount(rows.size());
        for (int index = 0; index < rows.size(); ++index)
        {
            const auto &row = rows.at(index);
            cell(view.table, index, 0, QFileInfo(row.source).fileName());
            cell(view.table, index, 1, QFileInfo(row.target).fileName());
            cell(view.table, index, 2, row.status);
        }
        view.table->setUpdatesEnabled(true);
    };
    const auto redraw = [&] {
        const auto rows = preview();
        paintRows(rows);
        clear->setEnabled(!rows.isEmpty());
        apply->setEnabled(std::any_of(rows.begin(), rows.end(), [](const RenameRow &row) { return row.ready; }));
        view.status->setText(rows.isEmpty() ? empty : QString("%1 个文件").arg(rows.size()));
    };
    const auto addPaths = [&](const QStringList &paths) {
        const auto previous = files.size();
        for (const auto &path : paths)
            if (QFileInfo(path).isFile())
            {
                const auto full = QFileInfo(path).absoluteFilePath();
                files.insert(full.toCaseFolded(), full);
            }
        redraw();
        return files.size() - previous;
    };
    panel.acceptFiles = [&](const QList<QUrl> &urls) {
        if (readingFolder)
            return;
        QStringList paths;
        for (const auto &url : urls)
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        addPaths(paths);
    };
    panel.setAcceptDrops(true);
    QObject::connect(add, &QPushButton::clicked, &panel, [&] {
        addPaths(QFileDialog::getOpenFileNames(&panel, "添加要重命名的文件"));
    });
    QObject::connect(chooseFolder, &QPushButton::clicked, &panel, [&] {
        const auto folder = QFileDialog::getExistingDirectory(&panel, "选择要批量重命名的目录", lastFolder);
        if (folder.isEmpty())
            return;
        lastFolder = folder;
        readingFolder = true;
        setBusy(true);
        view.status->setText("正在读取目录…");
        struct FolderFiles
        {
            QStringList paths;
            std::error_code error;
        };
        const auto contents = std::make_shared<FolderFiles>();
        auto *thread = QThread::create([folder, contents] {
            namespace fs = std::filesystem;
            auto &error = contents->error;
            for (fs::directory_iterator entry(folder.toStdWString(), error), end;
                 !error && entry != end; entry.increment(error))
            {
                const auto path = QString::fromStdWString(entry->path().native());
                if (QFileInfo(path).isFile())
                    contents->paths.append(path);
            }
        });
        QObject::connect(thread, &QThread::finished, &panel, [&, contents] {
            readingFolder = false;
            setBusy(false);
            if (contents->error)
                view.status->setText("无法读取所选目录。");
            else if (contents->paths.isEmpty())
                view.status->setText("该目录下没有文件。");
            else if (addPaths(contents->paths) == 0)
                view.status->setText("该目录下的文件已在列表中。");
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    });
    QObject::connect(clear, &QPushButton::clicked, &panel, [&] { files.clear(); redraw(); });
    for (auto *edit : {prefix, find, replace})
        QObject::connect(edit, &QLineEdit::textChanged, &panel, redraw);
    QObject::connect(apply, &QPushButton::clicked, &panel, [&] {
        auto rows = std::make_shared<QList<RenameRow>>(preview());
        const auto ready = std::count_if(rows->begin(), rows->end(), [](const RenameRow &row) { return row.ready; });
        if (!ready || !PanelStyle::confirm(&panel, "确认重命名", QString("修改 %1 个文件的名称？").arg(ready), "重命名"))
            return;
        panel.writingFiles = true;
        setBusy(true);
        view.status->setText("正在重命名…");
        auto *thread = QThread::create([rows] {
            for (auto &row : *rows)
                if (row.ready)
                {
                    QFile file(row.source);
                    row.completed = file.rename(row.target);
                    row.status = row.completed ? "已完成" : "失败 · " + file.errorString();
                }
        });
        QObject::connect(thread, &QThread::finished, &panel, [&, rows] {
            panel.writingFiles = false;
            setBusy(false);
            int done = 0;
            for (const auto &row : *rows)
                if (row.completed)
                {
                    ++done;
                    files.remove(row.source.toCaseFolded());
                }
            redraw();
            paintRows(*rows);
            view.status->setText(QString("完成 %1 项，跳过或失败 %2 项。").arg(done).arg(rows->size() - done));
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    });
    redraw();
    panel.show();
    return qApp->exec();
}
}

bool usesBuiltinPluginWindow(const QString &id, const QString &version)
{
    // These signed releases have a UI bundled with the host. Newer releases keep their own entry point.
    return (id == "file-search" || id == "batch-rename") && (version == "1.0.0" || version == "1.0.1");
}

int runBuiltinPlugin(const QString &id, bool dark)
{
    PanelStyle::setTheme(dark);
    if (id == "file-search")
        return fileSearch();
    if (id == "batch-rename")
        return batchRename();
    return 2;
}
