#include "memopage.h"
#include "ui/panelstyle.h"

#include <QtWidgets>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <utility>

namespace
{
using PanelStyle::Glyph;
using Memo::Field;
using Memo::Mask;
using Memo::Record;
using Memo::Type;

constexpr int idleMs = 5 * 60 * 1000;
constexpr int privateMs = 15 * 1000;
constexpr std::array<Glyph, 4> typeIcons{Glyph::Key, Glyph::Identity, Glyph::BankCard, Glyph::MemberCard};

QString localVaultPath()
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return directory.isEmpty() ? QString{} : QDir(directory).filePath("memo.dat");
}

QLabel *label(const QString &text, const char *role = "")
{
    auto *result = new QLabel(text);
    result->setTextFormat(Qt::PlainText);
    result->setObjectName(QString::fromLatin1(role));
    result->setWordWrap(true);
    return result;
}

void setGlyph(QPushButton &button, Glyph glyph, bool primary = false)
{
    button.setProperty("memoGlyph", static_cast<int>(glyph));
    button.setIcon(PanelStyle::icon(glyph, false, primary ? PanelStyle::tokens().accentInk : PanelStyle::tokens().iconInk));
    button.setIconSize({18, 18});
}

QPushButton *action(const QString &title, Glyph glyph, bool primary = false)
{
    auto *button = new QPushButton(title);
    if (primary)
        button->setObjectName("accent");
    setGlyph(*button, glyph, primary);
    return button;
}

QPushButton *iconButton(const QString &name, Glyph glyph)
{
    auto *button = action({}, glyph);
    button->setObjectName("memoIconButton");
    button->setFixedWidth(34);
    button->setAccessibleName(name);
    button->setToolTip(name);
    button->setProperty("deskAllowTooltip", true);
    return button;
}

void setRevealLabel(QPushButton &button, const QString &fieldName, bool visible)
{
    const auto name = (visible ? QStringLiteral("隐藏") : QStringLiteral("显示")) + fieldName;
    button.setAccessibleName(name);
    button.setToolTip(name);
    setGlyph(button, visible ? Glyph::EyeOff : Glyph::Eye);
}

QString fieldValue(const Record &record, const char *key)
{
    return record.fields.value(QString::fromLatin1(key));
}

QString summary(const Record &record)
{
    const auto platform = fieldValue(record, "platform");
    if (record.type == Type::Account)
    {
        const auto login = fieldValue(record, "login");
        if (!login.isEmpty())
            return Memo::maskedValue(login, Mask::Login);
    }
    else
    {
        const auto number = fieldValue(record, "number");
        if (!number.isEmpty())
            return (platform.isEmpty() ? QString{} : platform + " · ") + Memo::maskedValue(number, Mask::Tail);
    }
    return platform.isEmpty() ? Memo::recordTemplate(record.type).label : platform;
}

class RecordDelegate final : public QStyledItemDelegate
{
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto &tokens = PanelStyle::tokens();
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const QRect bounds = option.rect.adjusted(1, 1, -1, -1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(selected ? QPen(tokens.link) : Qt::NoPen);
        p->setBrush(selected ? tokens.midlight : option.state.testFlag(QStyle::State_MouseOver) ?
                    tokens.controlHover : QColor(Qt::transparent));
        p->drawRoundedRect(bounds, tokens.radiusControl, tokens.radiusControl);
        const auto type = index.data(Qt::UserRole + 1).toInt();
        const QRect iconRect(bounds.left() + 7, bounds.center().y() - 15, 32, 32);
        p->setBrush(tokens.midlight);
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(iconRect, 7, 7);
        PanelStyle::icon(typeIcons[type], false, tokens.link).paint(p, iconRect.adjusted(6, 6, -6, -6));
        const QRect content = bounds.adjusted(48, 4, -23, -4);
        auto titleFont = option.font;
        titleFont.setWeight(QFont::DemiBold);
        p->setFont(titleFont);
        p->setPen(tokens.text);
        p->drawText(QRect(content.topLeft(), QSize(content.width(), content.height() / 2)), Qt::AlignVCenter,
            QFontMetrics(titleFont).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, content.width()));
        p->setFont(option.font);
        p->setPen(tokens.placeholder);
        p->drawText(QRect(content.left(), content.center().y(), content.width(), content.height() / 2), Qt::AlignVCenter,
            option.fontMetrics.elidedText(index.data(Qt::UserRole + 2).toString(), Qt::ElideRight, content.width()));
        PanelStyle::icon(Glyph::Next, false, tokens.iconInk).paint(
            p, QRect(bounds.right() - 18, bounds.center().y() - 6, 12, 12));
        if (option.state.testFlag(QStyle::State_HasFocus))
        {
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(tokens.link, 1.5));
            p->drawRoundedRect(bounds.adjusted(2, 2, -2, -2), 6, 6);
        }
        p->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {170, qMax(54, option.fontMetrics.height() * 2 + 14)};
    }
};

class PrivateField final : public QLineEdit
{
  public:
    PrivateField()
    {
        setEchoMode(QLineEdit::Password);
        setContextMenuPolicy(Qt::NoContextMenu);
        setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText |
                            Qt::ImhNoAutoUppercase);
    }

  protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut))
        {
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }
};

void clearLayout(QLayout &layout)
{
    while (auto *item = layout.takeAt(0))
    {
        delete item->widget();
        if (auto *childLayout = item->layout())
            clearLayout(*childLayout);
        delete item;
    }
}
}

class MemoEditor final : public QDialog
{
  public:
    MemoEditor(QWidget *parent, const Record *record, Type initial,
               std::function<bool(Record, QString &)> save)
        : QDialog(parent), original(record ? *record : Record{}), activeType(record ? record->type : initial),
          saveRecord(std::move(save))
    {
        setWindowTitle(record ? "编辑记录" : "新建记录");
        setObjectName("memoEditor");
        setModal(true);
        PanelStyle::styleDialog(*this);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(20, 16, 20, 16);
        layout->setSpacing(10);
        layout->addWidget(label(windowTitle(), "cardName"));
        auto *form = new QFormLayout;
        form->setHorizontalSpacing(12);
        form->setVerticalSpacing(8);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        layout->addLayout(form);
        if (!record)
        {
            type = PanelStyle::choiceBox();
            type->setObjectName("memoRecordType");
            for (int i = 0; i < int(typeIcons.size()); ++i)
                type->addItem(Memo::recordTemplate(Type(i)).label);
            type->setCurrentIndex(int(activeType));
            auto *typeLabel = label("资料类型");
            typeLabel->setBuddy(type);
            form->addRow(typeLabel, type);
            connect(type, &QComboBox::currentIndexChanged, this, [this](int index) {
                drafts.insert(int(activeType), fieldInput());
                activeType = Type(index);
                drawFields(drafts.value(index));
            });
        }
        title = new QLineEdit(original.title);
        title->setObjectName("memoRecordTitle");
        title->setMaxLength(60);
        auto *titleLabel = label("记录名称（必填）");
        titleLabel->setBuddy(title);
        form->addRow(titleLabel, title);
        auto *fields = new QWidget;
        fieldLayout = new QGridLayout(fields);
        fieldLayout->setContentsMargins(0, 0, 0, 0);
        fieldLayout->setHorizontalSpacing(10);
        fieldLayout->setVerticalSpacing(4);
        fieldLayout->setColumnStretch(0, 1);
        fieldLayout->setColumnStretch(1, 1);
        layout->addWidget(fields);
        drawFields(original.fields);
        notes = new QPlainTextEdit(original.notes);
        notes->setObjectName("memoRecordNotes");
        notes->setMaximumHeight(74);
        notes->setTabChangesFocus(true);
        auto *notesLabel = label("备注");
        notesLabel->setBuddy(notes);
        layout->addWidget(notesLabel);
        layout->addWidget(notes);
        error = label({}, "memoError");
        error->hide();
        layout->addWidget(error);
        auto *buttons = new QHBoxLayout;
        auto *cancel = new QPushButton("取消");
        auto *apply = new QPushButton("保存记录");
        apply->setObjectName("accent");
        apply->setDefault(true);
        buttons->addStretch();
        buttons->addWidget(cancel);
        buttons->addWidget(apply);
        layout->addLayout(buttons);
        connect(cancel, &QPushButton::clicked, this, &MemoEditor::reject);
        connect(apply, &QPushButton::clicked, this, [this] { submit(); });
        connect(title, &QLineEdit::textChanged, this, [this] {
            if (error->text() == QStringLiteral("请输入便于识别的记录名称。") && !title->text().trimmed().isEmpty())
                error->hide();
        });
        revealTimer.setSingleShot(true);
        connect(&revealTimer, &QTimer::timeout, this, [this] { hideSensitive(); });
        captureFields = fieldInput();
        (type ? static_cast<QWidget *>(type) : title)->setFocus();
        resize(440, sizeHint().height());
    }

    void hideSensitive()
    {
        revealTimer.stop();
        if (!visibleInput)
            return;
        visibleInput->setEchoMode(QLineEdit::Password);
        setRevealLabel(*visibleButton, visibleLabel, false);
        visibleInput = nullptr;
        visibleButton = nullptr;
    }

    void discardAndClose()
    {
        hideSensitive();
        if (discardDialog)
            discardDialog->reject();
        title->clear();
        notes->clear();
        for (auto *field : std::as_const(inputs))
            field->clear();
        captureFields.clear();
        drafts.clear();
        original = {};
        QDialog::reject();
    }

    void showCaptureConflict()
    {
        setError("请保存记录或关闭编辑窗口，再开始截图或录屏。");
    }

  protected:
    void reject() override
    {
        hideSensitive();
        if (!hasChanges())
        {
            discardAndClose();
            return;
        }
        if (discardDialog)
            return;
        auto *box = new QMessageBox(QMessageBox::Question, "放弃未保存的更改？",
            "本次输入的内容将被清除。", QMessageBox::NoButton, this);
        PanelStyle::styleDialog(*box);
        auto *cancel = box->addButton("继续编辑", QMessageBox::RejectRole);
        auto *discard = box->addButton("放弃更改", QMessageBox::DestructiveRole);
        discard->setProperty("destructive", true);
        box->setDefaultButton(cancel);
        box->setEscapeButton(cancel);
        discardDialog = box;
        connect(box, &QMessageBox::finished, this, [this, box, discard] {
            discardDialog = nullptr;
            if (box->clickedButton() == discard)
                discardAndClose();
            box->deleteLater();
        });
        box->open();
    }

  private:
    QHash<QString, QString> fieldInput() const
    {
        QHash<QString, QString> fields;
        for (auto it = inputs.cbegin(); it != inputs.cend(); ++it)
            fields.insert(it.key(), it.value()->text());
        return fields;
    }

    bool hasChanges() const
    {
        if (title->text() != original.title || notes->toPlainText() != original.notes ||
            int(activeType) != initialType || fieldInput() != captureFields)
            return true;
        for (auto it = drafts.cbegin(); it != drafts.cend(); ++it)
            if (it.key() != initialType &&
                std::any_of(it->cbegin(), it->cend(), [](const QString &value) { return !value.isEmpty(); }))
                return true;
        return false;
    }

    void drawFields(const QHash<QString, QString> &values)
    {
        hideSensitive();
        clearLayout(*fieldLayout);
        inputs.clear();
        int i = 0;
        for (const auto &field : Memo::recordTemplate(activeType).fields)
        {
            const auto key = QString::fromLatin1(field.key);
            const bool privateInput = field.mask != Mask::Plain;
            QLineEdit *input = privateInput ? new PrivateField : new QLineEdit;
            input->setObjectName("memoField_" + key);
            input->setMaxLength(160);
            input->setMinimumWidth(0);
            input->setText(values.value(key));
            inputs.insert(key, input);
            auto *name = label(field.label);
            name->setBuddy(input);
            fieldLayout->addWidget(name, (i / 2) * 2, i % 2);
            auto *row = new QHBoxLayout;
            row->setSpacing(4);
            row->addWidget(input, 1);
            if (privateInput)
            {
                auto *show = iconButton("显示" + field.label, Glyph::Eye);
                row->addWidget(show);
                connect(show, &QPushButton::clicked, this, [this, input, show, name = field.label] {
                    const bool wasVisible = input == visibleInput;
                    hideSensitive();
                    if (wasVisible)
                        return;
                    visibleInput = input;
                    visibleButton = show;
                    visibleLabel = name;
                    input->setEchoMode(QLineEdit::Normal);
                    setRevealLabel(*show, name, true);
                    revealTimer.start(privateMs);
                });
            }
            fieldLayout->addLayout(row, (i / 2) * 2 + 1, i % 2);
            ++i;
        }
    }

    void submit()
    {
        hideSensitive();
        Record record = original;
        record.type = activeType;
        record.title = title->text().trimmed();
        record.notes = notes->toPlainText();
        record.fields = fieldInput();
        QString message;
        if (record.title.isEmpty())
        {
            message = "请输入便于识别的记录名称。";
            title->setFocus();
        }
        else if (record.notes.size() > 400)
        {
            message = "请将备注缩短到 400 个字符以内。";
            notes->setFocus();
        }
        else if (saveRecord(std::move(record), message))
        {
            title->clear();
            notes->clear();
            for (auto *input : std::as_const(inputs))
                input->clear();
            captureFields.clear();
            drafts.clear();
            original = {};
            accept();
            return;
        }
        setError(message);
    }

    void setError(const QString &message)
    {
        error->setText(message);
        error->show();
        QAccessibleEvent announce(error, QAccessible::Alert);
        QAccessible::updateAccessibility(&announce);
    }

    Record original;
    Type activeType;
    const int initialType = int(activeType);
    std::function<bool(Record, QString &)> saveRecord;
    QComboBox *type = nullptr;
    QLineEdit *title = nullptr, *visibleInput = nullptr;
    QPlainTextEdit *notes = nullptr;
    QLabel *error = nullptr;
    QPushButton *visibleButton = nullptr;
    QString visibleLabel;
    QGridLayout *fieldLayout = nullptr;
    QHash<QString, QLineEdit *> inputs;
    QHash<QString, QString> captureFields;
    QHash<int, QHash<QString, QString>> drafts;
    QPointer<QMessageBox> discardDialog;
    QTimer revealTimer;
};

MemoPage::MemoPage(QWidget *parent)
    : MemoPage(localVaultPath(),
        [](WId owner, bool password) {
            return password ? Memo::verifyWindowsPassword(owner) : Memo::verifyWindowsHello(owner);
        }, parent)
{
}

MemoPage::MemoPage(QString file, Verifier authenticate, QWidget *parent)
    : QScrollArea(parent), vault(std::move(file)), verifier(std::move(authenticate))
{
    setObjectName("memoPage");
    setAccessibleName("备忘录");
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    body->setProperty("deskWorkspace", true);
    body->setAutoFillBackground(false);
    viewport()->setAutoFillBackground(false);
    setWidget(body);
    auto *main = new QVBoxLayout(body);
    main->setContentsMargins(16, 8, 16, 16);
    main->setSpacing(12);
    auto *heading = new QVBoxLayout;
    heading->setSpacing(3);
    heading->addWidget(label("备忘录", "pageTitle"));
    heading->addWidget(label("管理常用的账号、证件与卡片", "muted"));
    main->addLayout(heading);

    auto *locked = PanelStyle::workspaceSurface(*main, 1);
    lockedPane = locked->parentWidget();
    lockedPane->setMinimumHeight(260);
    auto *lockIcon = label({});
    lockIcon->setProperty("memoBadge", int(Glyph::Lock));
    lockIcon->setPixmap(PanelStyle::icon(Glyph::Lock, true).pixmap({48, 48}));
    locked->addStretch();
    locked->addWidget(lockIcon, 0, Qt::AlignHCenter);
    locked->addWidget(label("备忘录已锁定", "cardName"), 0, Qt::AlignHCenter);
    locked->addWidget(label("验证当前 Windows 身份后即可访问记录。", "muted"), 0, Qt::AlignHCenter);
    hello = action("解锁备忘录", Glyph::Unlock, true);
    hello->setAccessibleName("解锁备忘录");
    password = new QPushButton("使用 Windows 密码");
    password->setObjectName("memoPasswordUnlock");
    auto *unlockActions = PanelStyle::adaptiveRow(*locked, 315, 8);
    unlockActions->setAlignment(Qt::AlignHCenter);
    unlockActions->addWidget(hello);
    unlockActions->addWidget(password);
    lockedStatus = label({}, "memoStatus");
    lockedStatus->setAlignment(Qt::AlignHCenter);
    locked->addWidget(lockedStatus);
    locked->addStretch();
    connect(hello, &QPushButton::clicked, this, [this] { verify(false); });
    connect(password, &QPushButton::clicked, this, [this] { verify(true); });

    unlockedPane = new QWidget;
    auto *workspace = new QVBoxLayout(unlockedPane);
    workspace->setContentsMargins(0, 0, 0, 0);
    workspace->setSpacing(10);
    main->addWidget(unlockedPane, 1);
    auto *toolbar = PanelStyle::adaptiveRow(*workspace, 444, 8);
    search = new QLineEdit;
    search->setObjectName("memoSearch");
    search->setClearButtonEnabled(true);
    search->setAccessibleName("搜索名称、平台或机构");
    search->setPlaceholderText("搜索名称、平台或机构");
    toolbar->addWidget(search, 1);
    auto *tools = new QHBoxLayout;
    tools->setSpacing(8);
    auto *lockButton = action("立即锁定", Glyph::Lock);
    lockButton->setObjectName("memoLock");
    add = action("新建记录", Glyph::Add, true);
    tools->addWidget(lockButton);
    tools->addWidget(add);
    toolbar->addLayout(tools);
    connect(lockButton, &QPushButton::clicked, this, [this] { lock(); });
    connect(add, &QPushButton::clicked, this, [this] { editRecord(true); });
    connect(search, &QLineEdit::textChanged, this, [this] {
        showingDetails = false;
        populateList();
    });

    auto *filter = new QHBoxLayout;
    filter->setSpacing(3);
    categories = new QButtonGroup(this);
    for (int i = -1; i < int(typeIcons.size()); ++i)
    {
        auto *button = i < 0 ? new QPushButton("全部") : action(Memo::recordTemplate(Type(i)).label, typeIcons[i]);
        button->setObjectName("memoFilter");
        button->setCheckable(true);
        button->setChecked(i < 0);
        if (i >= 0)
            button->setIconSize({15, 15});
        categories->addButton(button, i + 1);
        filter->addWidget(button);
    }
    filter->addStretch();
    workspace->addLayout(filter);
    connect(categories, &QButtonGroup::idClicked, this, [this](int id) {
        category = id - 1;
        showingDetails = false;
        populateList();
    });

    auto *columns = new QHBoxLayout;
    columns->setSpacing(12);
    workspace->addLayout(columns, 1);
    auto *list = PanelStyle::workspaceSurface(*columns, 3);
    listCard = list->parentWidget();
    listCard->setMinimumWidth(180);
    list->setContentsMargins(8, 8, 8, 8);
    list->setSpacing(5);
    auto *listHeader = new QHBoxLayout;
    count = label({}, "muted");
    listHeader->setContentsMargins(5, 0, 5, 0);
    listHeader->addWidget(label("记录", "section"));
    listHeader->addStretch();
    listHeader->addWidget(count);
    list->addLayout(listHeader);
    records = new QListWidget;
    records->setObjectName("memoRecords");
    records->setAccessibleName("备忘录记录");
    records->setItemDelegate(new RecordDelegate(records));
    records->setMouseTracking(true);
    records->setUniformItemSizes(true);
    records->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    records->setMinimumHeight(232);
    records->setSpacing(1);
    list->addWidget(records, 1);
    empty = label({}, "muted");
    empty->setAlignment(Qt::AlignCenter);
    list->addWidget(empty, 1);
    clearSearch = new QPushButton("清除搜索");
    addEmpty = new QPushButton("新建记录");
    list->addWidget(clearSearch, 0, Qt::AlignHCenter);
    list->addWidget(addEmpty, 0, Qt::AlignHCenter);
    connect(clearSearch, &QPushButton::clicked, this, [this] { search->clear(); search->setFocus(); });
    connect(addEmpty, &QPushButton::clicked, this, [this] { editRecord(true); });

    auto *detail = PanelStyle::workspaceSurface(*columns, 7);
    detailCard = detail->parentWidget();
    detail->setContentsMargins(14, 12, 14, 10);
    detail->setSpacing(8);
    back = action("返回列表", Glyph::Previous);
    detail->addWidget(back, 0, Qt::AlignLeft);
    detailLayout = new QVBoxLayout;
    detailLayout->setSpacing(8);
    detail->addLayout(detailLayout, 1);
    connect(back, &QPushButton::clicked, this, [this] {
        hideSensitive();
        showingDetails = false;
        updateLayoutMode();
        records->setFocus();
    });
    connect(records, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *current) {
        selected = current ? current->data(Qt::UserRole).toUuid() : QUuid{};
        renderDetails();
    });
    auto showDetails = [this](QListWidgetItem *) {
        showingDetails = true;
        updateLayoutMode();
        if (narrow)
            back->setFocus();
    };
    connect(records, &QListWidget::itemClicked, this, showDetails);
    connect(records, &QListWidget::itemActivated, this, showDetails);
    auto *footer = new QHBoxLayout;
    footer->addWidget(label("无操作 5 分钟后锁定", "muted"));
    feedback = label({}, "memoStatus");
    feedback->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    footer->addWidget(feedback, 1);
    workspace->addLayout(footer);

    for (auto *timer : {&idleTimer, &revealTimer, &clipboardTimer, &feedbackTimer})
        timer->setSingleShot(true);
    connect(&idleTimer, &QTimer::timeout, this, [this] { lock(); });
    connect(&revealTimer, &QTimer::timeout, this, [this] { hideSensitive(); });
    connect(&clipboardTimer, &QTimer::timeout, this, [this] { clearClipboard(); });
    connect(&feedbackTimer, &QTimer::timeout, feedback, &QLabel::clear);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            hideSensitive();
    });
    qApp->installEventFilter(this);
    unlockedPane->hide();
    updateLockedControls();
}

MemoPage::~MemoPage()
{
    qApp->removeEventFilter(this);
    if (clipboardSequence && window()->internalWinId())
        Memo::clearPrivateClipboard(window()->internalWinId(), clipboardSequence);
}

bool MemoPage::eventFilter(QObject *target, QEvent *event)
{
    if (open && (event->type() == QEvent::KeyPress || event->type() == QEvent::MouseButtonPress ||
                 event->type() == QEvent::Wheel || event->type() == QEvent::TouchBegin))
    {
        const auto *widget = qobject_cast<QWidget *>(target);
        if (widget && (widget->window() == window() || (editor && editor->isAncestorOf(widget))))
            idleTimer.start(idleMs);
    }
    return false;
}

void MemoPage::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    updateLayoutMode();
}

void MemoPage::hideEvent(QHideEvent *event)
{
    hideSensitive();
    if (verifying)
        ++request;
    QScrollArea::hideEvent(event);
}

void MemoPage::verify(bool usePassword)
{
    if (open || verifying || capturing)
        return;
    verifying = true;
    const auto attempt = ++request;
    updateLockedControls();
    const auto owner = window()->winId();
    auto result = std::make_shared<Memo::Verification>(Memo::Verification::Unavailable);
    auto *worker = QThread::create([authenticate = verifier, owner, usePassword, result] {
        *result = authenticate(owner, usePassword);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this, [this, result, attempt, usePassword] {
        verifying = false;
        if (attempt != request || capturing || !isVisible())
        {
            updateLockedControls();
            return;
        }
        switch (*result)
        {
        case Memo::Verification::Cancelled:
            updateLockedControls("已取消 Windows 身份验证。");
            (usePassword ? password : hello)->setFocus();
            return;
        case Memo::Verification::Unavailable:
            updateLockedControls(usePassword ? "当前无法打开 Windows 密码验证，请稍后重试。" :
                "此设备的 Windows Hello 当前不可用，可以使用当前 Windows 账户的密码解锁。");
            (usePassword ? hello : password)->setFocus();
            return;
        case Memo::Verification::Rejected:
            updateLockedControls("Windows 身份验证未通过，请使用当前登录的账户重试。");
            (usePassword ? password : hello)->setFocus();
            return;
        case Memo::Verification::Verified:
            break;
        }
        QString error;
        if (!vault.open(error))
        {
            updateLockedControls(error);
            (usePassword ? password : hello)->setFocus();
            return;
        }
        open = true;
        lockedPane->hide();
        unlockedPane->show();
        populateList();
        idleTimer.start(idleMs);
        search->setFocus();
    });
    worker->start();
}

void MemoPage::updateLockedControls(const QString &message)
{
    hello->setEnabled(!verifying && !capturing);
    password->setEnabled(!verifying && !capturing);
    if (capturing)
        lockedStatus->setText("请在截图或录屏结束后解锁。");
    else if (verifying)
        lockedStatus->setText("正在等待 Windows 身份验证…");
    else
        lockedStatus->setText(message);
    lockedStatus->setVisible(!lockedStatus->text().isEmpty());
    if (!lockedStatus->text().isEmpty())
    {
        QAccessibleEvent announce(lockedStatus, QAccessible::Alert);
        QAccessible::updateAccessibility(&announce);
    }
}

void MemoPage::setCaptureActive(bool active)
{
    if (capturing == active)
        return;
    capturing = active;
    if (capturing)
        lock();
    else
        updateLockedControls();
}

bool MemoPage::allowCapture()
{
    if (!editor || !editor->isVisible())
        return true;
    editor->showCaptureConflict();
    return false;
}

void MemoPage::lock()
{
    ++request;
    hideSensitive();
    clearClipboard();
    if (!open)
    {
        updateLockedControls();
        return;
    }
    open = false;
    idleTimer.stop();
    feedbackTimer.stop();
    if (editor)
        editor->discardAndClose();
    if (deleteDialog)
    {
        deleteDialog->setText({});
        deleteDialog->reject();
    }
    vault.close();
    selected = {};
    category = -1;
    showingDetails = false;
    categories->button(0)->setChecked(true);
    QSignalBlocker searchSignals(search), recordSignals(records);
    search->clear();
    records->clear();
    count->clear();
    feedback->clear();
    clearLayout(*detailLayout);
    privacy = nullptr;
    unlockedPane->hide();
    lockedPane->show();
    updateLockedControls();
    if (isVisible() && hello->isEnabled())
        hello->setFocus();
}

const Record *MemoPage::currentRecord() const
{
    for (const auto &record : vault.records())
        if (record.id == selected)
            return &record;
    return nullptr;
}

void MemoPage::populateList()
{
    if (!open)
        return;
    const QSignalBlocker ignore(records);
    records->clear();
    const auto query = search->text().trimmed();
    QListWidgetItem *current = nullptr;
    for (const auto &record : vault.records())
    {
        if (category >= 0 && int(record.type) != category)
            continue;
        if (!record.title.contains(query, Qt::CaseInsensitive) &&
            !fieldValue(record, "platform").contains(query, Qt::CaseInsensitive))
            continue;
        const auto caption = summary(record);
        auto *item = new QListWidgetItem(record.title, records);
        item->setData(Qt::UserRole, record.id);
        item->setData(Qt::UserRole + 1, int(record.type));
        item->setData(Qt::UserRole + 2, caption);
        item->setData(Qt::AccessibleTextRole, record.title + "，" + caption);
        if (record.id == selected)
            current = item;
    }
    if (!current)
        current = records->item(0);
    records->setCurrentItem(current);
    selected = current ? current->data(Qt::UserRole).toUuid() : QUuid{};
    count->setText(QString("%1 条记录").arg(records->count()));
    const bool hasRecords = records->count() > 0;
    records->setVisible(hasRecords);
    empty->setVisible(!hasRecords);
    empty->setText(!query.isEmpty() ? "没有匹配的记录" :
        vault.records().isEmpty() ? "还没有记录" : "这一分类还没有记录");
    clearSearch->setVisible(!hasRecords && !query.isEmpty());
    addEmpty->setVisible(!hasRecords && query.isEmpty());
    renderDetails();
}

void MemoPage::updateLayoutMode()
{
    if (!back)
        return;
    narrow = viewport()->width() < 565;
    const bool details = !selected.isNull();
    listCard->setVisible(!narrow || !showingDetails || !details);
    detailCard->setVisible(details && (!narrow || showingDetails));
    back->setVisible(narrow);
}

void MemoPage::renderDetails()
{
    hideSensitive();
    clearLayout(*detailLayout);
    privacy = nullptr;
    updateLayoutMode();
    const auto *record = currentRecord();
    if (!record)
        return;

    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    auto *typeIcon = label({});
    const auto glyph = typeIcons[int(record->type)];
    typeIcon->setProperty("memoBadge", int(glyph));
    typeIcon->setPixmap(PanelStyle::icon(glyph, true).pixmap({40, 40}));
    header->addWidget(typeIcon);
    auto *meta = new QVBoxLayout;
    meta->setSpacing(0);
    auto *title = label(record->title, "cardName");
    title->setObjectName("memoDetailTitle");
    QFont font = title->font();
    font.setWeight(QFont::DemiBold);
    font.setPointSizeF(font.pointSizeF() + 2);
    title->setFont(font);
    meta->addWidget(title);
    const auto &type = Memo::recordTemplate(record->type);
    meta->addWidget(label(type.label + " · 更新于 " + record->updated.toLocalTime().toString("yyyy/MM/dd"), "muted"));
    header->addLayout(meta, 1);
    auto *edit = action("编辑", Glyph::Rename);
    edit->setObjectName("memoEdit");
    header->addWidget(edit, 0, Qt::AlignTop);
    connect(edit, &QPushButton::clicked, this, [this] { editRecord(false); });
    detailLayout->addLayout(header);

    auto *fieldTable = new QFrame;
    fieldTable->setObjectName("memoFields");
    auto *table = new QVBoxLayout(fieldTable);
    table->setContentsMargins(10, 4, 6, 4);
    table->setSpacing(0);
    for (const auto &field : type.fields)
    {
        if (table->count())
            table->addWidget(PanelStyle::sectionDivider());
        auto *row = new QHBoxLayout;
        row->setSpacing(4);
        row->setContentsMargins(0, 2, 0, 2);
        auto *caption = label(field.label, "muted");
        caption->setMinimumWidth(72);
        row->addWidget(caption);
        const auto text = fieldValue(*record, field.key);
        auto *value = label(Memo::maskedValue(text, field.mask));
        value->setObjectName("memoValue_" + QString::fromLatin1(field.key));
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        if (field.mask != Mask::Plain)
            value->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        row->addWidget(value, 1);
        if (!text.isEmpty() && field.mask != Mask::Plain)
        {
            auto *show = iconButton("显示" + field.label, Glyph::Eye);
            row->addWidget(show);
            connect(show, &QPushButton::clicked, this, [this, field, value, show] { toggleValue(field, *value, *show); });
        }
        if (!text.isEmpty())
        {
            auto *copy = iconButton("复制" + field.label, Glyph::Copy);
            row->addWidget(copy);
            connect(copy, &QPushButton::clicked, this, [this, field] { copyValue(field); });
        }
        if (text.isEmpty())
            row->addStrut(32);
        table->addLayout(row);
    }
    detailLayout->addWidget(fieldTable);
    auto *notes = label(record->notes.isEmpty() ? "未填写" : record->notes);
    notes->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    detailLayout->addWidget(label("备注", "muted"));
    detailLayout->addWidget(notes);
    detailLayout->addStretch();
    detailLayout->addWidget(PanelStyle::sectionDivider());
    auto *footer = new QHBoxLayout;
    privacy = label("敏感字段已隐藏", "muted");
    footer->addWidget(privacy, 1);
    auto *remove = new QPushButton("删除记录");
    remove->setObjectName("memoDelete");
    remove->setProperty("destructive", true);
    footer->addWidget(remove);
    connect(remove, &QPushButton::clicked, this, [this] { deleteRecord(); });
    detailLayout->addLayout(footer);
}

void MemoPage::editRecord(bool create)
{
    if (!open || editor)
        return;
    const auto *record = create ? nullptr : currentRecord();
    if (!create && !record)
        return;
    hideSensitive();
    auto *dialog = new MemoEditor(this, record, category >= 0 ? Type(category) : Type::Account,
        [this](Record entry, QString &error) {
            if (!open || !vault.save(std::move(entry), error))
                return false;
            const auto &saved = vault.records().first();
            selected = saved.id;
            if (category >= 0)
                category = int(saved.type);
            return true;
        });
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    editor = dialog;
    connect(dialog, &QDialog::accepted, this, [this] {
        const QSignalBlocker ignore(search);
        search->clear();
        categories->button(category + 1)->setChecked(true);
        showingDetails = true;
        populateList();
        showFeedback("记录已保存");
        if (narrow)
            back->setFocus();
        else
            records->setFocus();
    });
    dialog->open();
}

void MemoPage::deleteRecord()
{
    const auto *record = currentRecord();
    if (!open || !record || deleteDialog)
        return;
    hideSensitive();
    const auto id = record->id;
    auto *box = new QMessageBox(QMessageBox::Question, "删除这条记录？",
        QString("「%1」删除后无法恢复。").arg(record->title), QMessageBox::NoButton, this);
    box->setTextFormat(Qt::PlainText);
    PanelStyle::styleDialog(*box);
    auto *cancel = box->addButton("取消", QMessageBox::RejectRole);
    auto *remove = box->addButton("确认删除", QMessageBox::DestructiveRole);
    remove->setProperty("destructive", true);
    box->setDefaultButton(cancel);
    box->setEscapeButton(cancel);
    box->setAttribute(Qt::WA_DeleteOnClose);
    deleteDialog = box;
    connect(box, &QMessageBox::finished, this, [this, box, remove, id] {
        deleteDialog = nullptr;
        if (!open || box->clickedButton() != remove)
            return;
        QString error;
        if (!vault.remove(id, error))
        {
            showFeedback(error, true);
            return;
        }
        clearClipboard();
        showingDetails = false;
        populateList();
        showFeedback("记录已删除");
        add->setFocus();
    });
    box->open();
}

void MemoPage::hideSensitive()
{
    revealTimer.stop();
    if (revealedValue && revealButton)
    {
        revealedValue->setText(maskedText);
        setRevealLabel(*revealButton, revealLabel, false);
    }
    revealedValue = nullptr;
    revealButton = nullptr;
    maskedText.clear();
    revealLabel.clear();
    if (privacy)
        privacy->setText("敏感字段已隐藏");
    if (editor)
        editor->hideSensitive();
}

void MemoPage::toggleValue(const Field &field, QLabel &value, QPushButton &button)
{
    const auto *record = currentRecord();
    const bool wasRevealed = revealedValue == &value;
    hideSensitive();
    if (!open || !record || wasRevealed)
        return;
    maskedText = value.text();
    revealLabel = field.label;
    revealedValue = &value;
    revealButton = &button;
    value.setText(fieldValue(*record, field.key));
    setRevealLabel(button, revealLabel, true);
    privacy->setText("显示中 · 15 秒后隐藏");
    revealTimer.start(privateMs);
}

void MemoPage::copyValue(const Field &field)
{
    const auto *record = currentRecord();
    if (!open || !record)
        return;
    const auto sequence = Memo::copyPrivateText(window()->winId(), fieldValue(*record, field.key));
    if (!sequence)
    {
        showFeedback("剪贴板暂不可用，请稍后重试。", true);
        return;
    }
    clipboardSequence = sequence;
    clipboardTimer.start(privateMs);
    showFeedback("已复制" + field.label + "，15 秒后清理剪贴板");
}

void MemoPage::clearClipboard()
{
    clipboardTimer.stop();
    if (!clipboardSequence)
        return;
    if (Memo::clearPrivateClipboard(window()->winId(), clipboardSequence))
        clipboardSequence = 0;
    else
        clipboardTimer.start(250);
}

void MemoPage::showFeedback(const QString &message, bool error)
{
    feedbackTimer.stop();
    feedback->setObjectName(error ? "memoError" : "memoStatus");
    feedback->style()->unpolish(feedback);
    feedback->style()->polish(feedback);
    feedback->setText(message);
    QAccessibleEvent announce(feedback, QAccessible::Alert);
    QAccessible::updateAccessibility(&announce);
    if (!error)
        feedbackTimer.start(4200);
}

void MemoPage::refreshTheme()
{
    for (auto *button : findChildren<QPushButton *>())
        if (const auto glyph = button->property("memoGlyph"); glyph.isValid())
            setGlyph(*button, Glyph(glyph.toInt()), button->objectName() == QStringLiteral("accent"));
    for (auto *badge : findChildren<QLabel *>())
        if (const auto glyph = badge->property("memoBadge"); glyph.isValid())
            badge->setPixmap(PanelStyle::icon(Glyph(glyph.toInt()), true).pixmap(badge->sizeHint()));
    records->viewport()->update();
}
