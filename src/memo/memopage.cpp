#include "memopage.h"
#include "ui/panelstyle.h"
#include "ui/stepbox.h"

#include <QtWidgets>
#include <QStandardPaths>

#include <array>
#include <utility>

namespace
{
using PanelStyle::Glyph;
using Memo::Field;
using Memo::Mask;
using Memo::Record;
using Memo::Type;

constexpr int privateMs = 15 * 1000;
constexpr auto loginPlaceholder = "请输入用户名、邮箱或手机号";
constexpr auto passwordPlaceholder = "请输入密码";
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

class DialogHeading final : public QWidget
{
  protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && window()->windowHandle() && window()->windowHandle()->startSystemMove())
            event->accept();
        else
            QWidget::mousePressEvent(event);
    }
};

QVBoxLayout *dialogLayout(QDialog &dialog, const char *role, Glyph glyph, const QString &title)
{
    dialog.setProperty("memoRole", QString::fromLatin1(role));
    dialog.setObjectName("panel");
    dialog.setWindowTitle(title);
    dialog.setProperty("deskWorkspace", true);
    dialog.setProperty("deskOpaquePanel", true);
    PanelStyle::roundWindow(dialog, PanelStyle::tokens().radiusPanel);
    PanelStyle::styleDialog(dialog);
    auto *layout = new QVBoxLayout(&dialog);
    constexpr int inset = PanelStyle::panelShadowMargin + PanelStyle::workspaceInset;
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(PanelStyle::cardGap);
    auto *heading = new DialogHeading;
    auto *header = new QHBoxLayout(heading);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(PanelStyle::controlGap);
    auto *badge = label({});
    badge->setPixmap(PanelStyle::icon(glyph, true).pixmap(QSize(36, 36), dialog.devicePixelRatioF()));
    header->addWidget(badge, 0, Qt::AlignVCenter);
    header->addWidget(label(title, "featureName"), 1);
    auto *close = new QToolButton;
    close->setObjectName("closeWindow");
    close->setAccessibleName("关闭弹窗");
    close->setIcon(PanelStyle::icon(Glyph::Close, false, PanelStyle::tokens().iconInk));
    close->setIconSize({18, 18});
    close->setFixedSize(32, 32);
    close->setCursor(Qt::PointingHandCursor);
    close->setFocusPolicy(Qt::StrongFocus);
    QObject::connect(close, &QToolButton::clicked, &dialog, &QDialog::reject);
    header->addWidget(close, 0, Qt::AlignVCenter);
    layout->addWidget(heading);
    return layout;
}

QFormLayout *dialogForm(QVBoxLayout &card)
{
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(PanelStyle::cardGap);
    form->setVerticalSpacing(PanelStyle::controlGap);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    card.addLayout(form);
    return form;
}

QLabel *fieldLabel(const QString &name, QWidget &input)
{
    auto *caption = label(name, "workspaceField");
    caption->setWordWrap(false);
    caption->setBuddy(&input);
    input.setAccessibleName(name);
    return caption;
}

void formField(QFormLayout &form, int row, const QString &name, QWidget &input)
{
    form.insertRow(row, fieldLabel(name, input), &input);
}

QPushButton *dialogButton(QHBoxLayout &row, const QString &title, bool primary = false)
{
    auto *button = new QPushButton(title);
    button->setCursor(Qt::PointingHandCursor);
    button->setProperty("toolboxAction", true);
    button->setAutoDefault(primary);
    if (primary)
    {
        button->setObjectName("accent");
        button->setDefault(true);
    }
    row.addWidget(button);
    return button;
}

QDialog *confirmationDialog(QWidget *parent, const char *role, Glyph glyph, const QString &title,
                            const QString &message, const QString &confirm, const QString &cancel = "取消")
{
    auto *dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = dialogLayout(*dialog, role, glyph, title);
    auto *card = PanelStyle::workspaceSurface(*layout);
    card->addWidget(label(message, "memoConfirmationText"));
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(PanelStyle::controlGap);
    buttons->addStretch();
    auto *back = dialogButton(*buttons, cancel);
    back->setDefault(true);
    auto *apply = dialogButton(*buttons, confirm);
    apply->setProperty("destructive", true);
    layout->addLayout(buttons);
    back->setFocus();
    QObject::connect(back, &QPushButton::clicked, dialog, &QDialog::reject);
    QObject::connect(apply, &QPushButton::clicked, dialog, &QDialog::accept);
    dialog->setMinimumWidth(410);
    return dialog;
}

void setRevealLabel(QPushButton &button, const QString &fieldName, bool visible)
{
    const auto name = (visible ? QStringLiteral("隐藏") : QStringLiteral("显示")) + fieldName;
    button.setAccessibleName(name);
    button.setToolTip(name);
    setGlyph(button, visible ? Glyph::EyeOff : Glyph::Eye);
}

void setRevealLabel(QLineEdit &input, QAction &action, const QString &fieldName, bool visible)
{
    const auto name = (visible ? QStringLiteral("隐藏") : QStringLiteral("显示")) + fieldName;
    action.setText(name);
    action.setToolTip(name);
    action.setIcon(PanelStyle::icon(visible ? Glyph::EyeOff : Glyph::Eye, false, PanelStyle::tokens().iconInk));
    for (auto *button : input.findChildren<QToolButton *>(Qt::FindDirectChildrenOnly))
    {
        button->setAccessibleName(name);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setProperty("deskAllowTooltip", true);
    }
}

QAction *visibilityAction(QLineEdit &input, const QString &name)
{
    auto *action = new QAction(&input);
    input.addAction(action, QLineEdit::TrailingPosition);
    setRevealLabel(input, *action, name, false);
    return action;
}

QString fieldValue(const Record &record, const char *key)
{
    return record.fields.value(QString::fromLatin1(key));
}

QString summary(const Record &record)
{
    if (record.type == Type::Account)
    {
        QString text = Memo::recordTemplate(record.type).label;
        for (const auto &credential : record.credentials)
            if (!credential.login.isEmpty())
            {
                text = credential.login;
                break;
            }
        if (record.credentials.size() > 1)
            text += QString(" · %1 组").arg(record.credentials.size());
        return text;
    }
    const auto platform = fieldValue(record, "platform");
    const auto number = fieldValue(record, "number");
    if (!number.isEmpty())
        return (platform.isEmpty() ? QString{} : platform + " · ") + Memo::maskedValue(number, Mask::Tail);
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
        p->setPen(Qt::NoPen);
        p->setBrush(selected ? tokens.midlight : option.state.testFlag(QStyle::State_MouseOver) ?
                    tokens.controlHover : QColor(Qt::transparent));
        p->drawRoundedRect(bounds, tokens.radiusControl, tokens.radiusControl);
        if (selected)
        {
            p->setBrush(tokens.link);
            p->drawRoundedRect(QRect(bounds.left() + 2, bounds.top() + 10, 3, bounds.height() - 20), 1.5, 1.5);
        }
        const auto type = index.data(Qt::UserRole + 1).toInt();
        const QRect iconRect(bounds.left() + 7, bounds.center().y() - 15, 32, 32);
        p->setBrush(selected ? tokens.highlight : tokens.alternateBase);
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(iconRect, 9, 9);
        PanelStyle::icon(typeIcons[type], false, selected ? tokens.highlightedText : tokens.iconInk).paint(p, iconRect.adjusted(6, 6, -6, -6));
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
            p->setPen(QPen(tokens.link, 1, Qt::DashLine));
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
        setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText |
                            Qt::ImhNoAutoUppercase);
    }

  protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        QMenu menu;
        PanelStyle::styleMenu(menu);
        const auto *contents = QGuiApplication::clipboard()->mimeData();
        auto *pasteAction = menu.addAction("粘贴", this, &QLineEdit::paste);
        pasteAction->setEnabled(!isReadOnly() && contents && contents->hasText());
        menu.addAction("全选", this, &QLineEdit::selectAll);
        menu.exec(event->globalPos());
    }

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

PrivateField *passwordInput(QFormLayout &form, const QString &name, const char *objectName)
{
    auto *input = new PrivateField;
    input->setObjectName(QString::fromLatin1(objectName));
    input->setMaxLength(160);
    formField(form, form.rowCount(), name, *input);
    auto *show = visibilityAction(*input, name);
    auto *timer = new QTimer(input);
    timer->setSingleShot(true);
    auto showValue = [input, show, name, timer](bool visible) {
        input->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
        setRevealLabel(*input, *show, name, visible);
        if (visible)
            timer->start(privateMs);
        else
            timer->stop();
    };
    QObject::connect(show, &QAction::triggered, input, [input, showValue] {
        showValue(input->echoMode() == QLineEdit::Password);
    });
    QObject::connect(timer, &QTimer::timeout, input, [showValue] { showValue(false); });
    QObject::connect(qApp, &QGuiApplication::applicationStateChanged, input, [showValue](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            showValue(false);
    });
    return input;
}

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
    struct CredentialInputs
    {
        QFrame *group;
        QLabel *heading;
        QLineEdit *login;
        QLineEdit *password;
        QPushButton *remove;
    };

  public:
    MemoEditor(QWidget *parent, const Record *record, Type initial,
               std::function<bool(Record, QString &)> save)
        : QDialog(parent), original(record ? *record : Record{}), recordType(record ? record->type : initial),
          saveRecord(std::move(save))
    {
        setModal(true);
        auto *layout = dialogLayout(*this, "memoEditor", record ? Glyph::Rename : Glyph::Memo, record ? "编辑记录" : "新建记录");
        auto *card = PanelStyle::workspaceSurface(*layout);
        const auto stackedField = [card](const QString &name, QWidget &input) {
            auto *field = new QVBoxLayout;
            field->setSpacing(PanelStyle::textGap);
            field->addWidget(fieldLabel(name, input));
            field->addWidget(&input);
            card->addLayout(field);
            return field;
        };
        title = new QLineEdit(original.title);
        title->setObjectName("memoRecordTitle");
        title->setMaxLength(60);
        title->setPlaceholderText(recordType == Type::Account ? "例如：个人邮箱" : "请输入名称");
        auto *nameField = stackedField("名称（必填）", *title);
        titleError = label({}, "memoTitleError");
        titleError->hide();
        nameField->addWidget(titleError);
        QWidget *lastField = nullptr;
        if (recordType == Type::Account)
        {
            auto *section = new QVBoxLayout;
            section->setSpacing(PanelStyle::controlGap);
            auto *actions = new QHBoxLayout;
            actions->addWidget(label("账号密码", "workspaceField"), 1);
            addCredential = action("添加账号", Glyph::Add);
            addCredential->setAutoDefault(false);
            actions->addWidget(addCredential);
            section->addLayout(actions);
            accountScroll = new QScrollArea;
            accountScroll->setObjectName("memoCredentialScroll");
            accountScroll->setAccessibleName("账号密码");
            accountScroll->setWidgetResizable(true);
            accountScroll->setFocusPolicy(Qt::NoFocus);
            accountScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            accountScroll->setFrameShape(QFrame::NoFrame);
            accountScroll->setFixedHeight(0);
            accountScroll->viewport()->setAutoFillBackground(false);
            auto *accountContent = new QWidget;
            accountScroll->setWidget(accountContent);
            accountContent->setAutoFillBackground(false);
            accountGroups = new QVBoxLayout(accountContent);
            accountGroups->setContentsMargins(0, 0, 0, 0);
            accountGroups->setSpacing(PanelStyle::controlGap);
            accountGroups->setAlignment(Qt::AlignTop);
            section->addWidget(accountScroll);
            card->addLayout(section);
            connect(addCredential, &QPushButton::clicked, this, [this] {
                auto *input = addCredentialFields({});
                updateCredentialFields();
                focusCredential(input);
            });
            if (original.credentials.isEmpty())
                addCredentialFields({});
            else
                for (const auto &credential : original.credentials)
                    addCredentialFields(credential);
        }
        else
            lastField = addFields(*dialogForm(*card));
        notes = new QPlainTextEdit(original.notes);
        notes->setObjectName("memoRecordNotes");
        notes->setPlaceholderText("请输入备注（选填）");
        notes->setFixedHeight(66);
        notes->setTabChangesFocus(true);
        stackedField("备注", *notes);
        if (lastField)
            QWidget::setTabOrder(lastField, notes);
        error = label({}, "memoError");
        error->hide();
        card->addWidget(error);
        auto *buttons = new QHBoxLayout;
        buttons->setSpacing(PanelStyle::controlGap);
        buttons->addStretch();
        auto *cancel = dialogButton(*buttons, "取消");
        auto *apply = dialogButton(*buttons, "保存记录", true);
        layout->addLayout(buttons);
        connect(cancel, &QPushButton::clicked, this, &MemoEditor::reject);
        connect(apply, &QPushButton::clicked, this, [this] { submit(); });
        connect(title, &QLineEdit::textChanged, this, [this] {
            if (!title->text().trimmed().isEmpty())
                titleError->hide();
        });
        revealTimer.setSingleShot(true);
        connect(&revealTimer, &QTimer::timeout, this, [this] { hideSensitive(); });
        title->setFocus();
        setMinimumWidth(500);
        if (accountScroll)
            updateCredentialFields();
        resize(516, sizeHint().height());
    }

    void hideSensitive()
    {
        revealTimer.stop();
        if (!visibleInput)
            return;
        visibleInput->setEchoMode(QLineEdit::Password);
        setRevealLabel(*visibleInput, *visibleButton, visibleLabel, false);
        visibleInput = nullptr;
        visibleButton = nullptr;
    }

    void discardAndClose()
    {
        hideSensitive();
        if (discardDialog)
            discardDialog->reject();
        clearInputs();
        QDialog::reject();
    }

    void showCaptureConflict()
    {
        setError("请保存记录或关闭编辑窗口，再开始截图或录屏。");
    }

    void showLockPending()
    {
        setError("免验证时间已到，关闭编辑窗口后将锁定备忘录。");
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
        auto *box = confirmationDialog(this, "memoDiscardDialog", Glyph::Warning, "放弃更改",
            "本次输入的内容将被清除。", "放弃更改", "继续编辑");
        discardDialog = box;
        connect(box, &QDialog::finished, this, [this](int result) {
            discardDialog = nullptr;
            if (result == QDialog::Accepted)
                discardAndClose();
        });
        box->open();
    }

  private:
    bool hasChanges() const
    {
        if (title->text() != original.title || notes->toPlainText() != original.notes)
            return true;
        if (recordType == Type::Account)
            return readCredentials() != original.credentials;
        for (auto it = inputs.cbegin(); it != inputs.cend(); ++it)
            if (it.value()->text() != original.fields.value(it.key()))
                return true;
        return false;
    }

    QWidget *addFields(QFormLayout &form)
    {
        QWidget *previous = title;
        for (const auto &field : Memo::recordTemplate(recordType).fields)
        {
            const auto key = QString::fromLatin1(field.key);
            auto *input = makeInput(key, field.label, original.fields.value(key), field.mask);
            formField(form, form.rowCount(), field.label, *input);
            inputs.insert(key, input);
            QWidget::setTabOrder(previous, input);
            previous = lastControl(input);
        }
        return previous;
    }

    QLineEdit *makeInput(const QString &key, const QString &name, const QString &text, Mask mask)
    {
        const bool privateInput = mask != Mask::Plain;
        QLineEdit *input = privateInput ? new PrivateField : new QLineEdit;
        input->setObjectName("memoField_" + key);
        input->setMaxLength(160);
        input->setText(text);
        if (privateInput)
        {
            auto *show = visibilityAction(*input, name);
            connect(show, &QAction::triggered, this, [this, input, show] {
                const bool wasVisible = input == visibleInput;
                hideSensitive();
                if (wasVisible)
                    return;
                visibleInput = input;
                visibleButton = show;
                visibleLabel = input->accessibleName();
                input->setEchoMode(QLineEdit::Normal);
                setRevealLabel(*input, *show, visibleLabel, true);
                revealTimer.start(privateMs);
            });
        }
        return input;
    }

    static QWidget *lastControl(QLineEdit *input)
    {
        if (auto *button = input->findChild<QToolButton *>(QString{}, Qt::FindDirectChildrenOnly);
            button && !button->isHidden())
            return button;
        return input;
    }

    QLineEdit *addCredentialFields(const Memo::Credential &credential)
    {
        auto *group = new QFrame;
        group->setObjectName("memoFields");
        auto *content = new QVBoxLayout(group);
        content->setContentsMargins(10, 8, 10, 10);
        content->setSpacing(4);
        auto *header = new QHBoxLayout;
        auto *heading = label({}, "muted");
        header->addWidget(heading, 1);
        auto *remove = dialogButton(*header, "移除");
        remove->setObjectName("memoRemoveCredential");
        content->addLayout(header);
        auto *fields = new QHBoxLayout;
        fields->setSpacing(PanelStyle::controlGap);
        content->addLayout(fields);
        auto addField = [&](const QString &key, const QString &name, const QString &value, Mask mask, int stretch) {
            auto *field = new QVBoxLayout;
            field->setSpacing(4);
            auto *input = makeInput(key, name, value, mask);
            field->addWidget(fieldLabel(name, *input));
            field->addWidget(input);
            fields->addLayout(field, stretch);
            return input;
        };
        auto *login = addField("login", "账号", credential.login, Mask::Plain, 3);
        login->setPlaceholderText(loginPlaceholder);
        auto *password = addField("password", "密码", credential.password, Mask::Hidden, 2);
        password->setPlaceholderText(passwordPlaceholder);
        accountGroups->addWidget(group);
        credentials.append({group, heading, login, password, remove});
        connect(remove, &QPushButton::clicked, this, [this, group] {
            if (credentials.size() <= 1)
                return;
            for (qsizetype i = 0; i < credentials.size(); ++i)
                if (credentials.at(i).group == group)
                {
                    hideSensitive();
                    const auto pair = credentials.takeAt(i);
                    pair.login->clear();
                    pair.password->clear();
                    accountGroups->removeWidget(group);
                    group->hide();
                    group->deleteLater();
                    updateCredentialFields();
                    focusCredential(credentials.at(qMin(i, credentials.size() - 1)).login);
                    break;
                }
        });
        return login;
    }

    void focusCredential(QLineEdit *input)
    {
        input->setFocus();
        QTimer::singleShot(0, input, [this, input] {
            if (focusWidget() != input)
                return;
            auto *group = input->parentWidget();
            auto *viewport = accountScroll->viewport();
            if (group->height() <= viewport->height())
            {
                accountScroll->ensureWidgetVisible(group, 0, 0);
                return;
            }
            accountScroll->ensureWidgetVisible(input, 0, 8);
        });
    }

    void updateCredentialFields()
    {
        hideSensitive();
        const bool multiple = credentials.size() > 1;
        QWidget::setTabOrder(title, addCredential);
        QWidget *previous = addCredential;
        int index = 0;
        for (const auto &pair : std::as_const(credentials))
        {
            ++index;
            const QString suffix = multiple ? QString(" %1").arg(index) : QString{};
            const QString loginLabel = "账号" + suffix;
            const QString passwordLabel = "密码" + suffix;
            pair.login->setAccessibleName(loginLabel);
            pair.password->setAccessibleName(passwordLabel);
            const QString removeLabel = QString("移除第 %1 组账号密码").arg(index);
            pair.heading->setText(QString("第 %1 组").arg(index));
            pair.heading->setVisible(multiple);
            pair.remove->setAccessibleName(removeLabel);
            pair.remove->setToolTip(removeLabel);
            pair.remove->setVisible(multiple);
            setRevealLabel(*pair.password, *pair.password->actions().constFirst(), passwordLabel, false);
            QWidget::setTabOrder(previous, pair.login);
            QWidget::setTabOrder(pair.login, pair.password);
            previous = lastControl(pair.password);
            if (multiple)
            {
                QWidget::setTabOrder(previous, pair.remove);
                previous = pair.remove;
            }
        }
        QWidget::setTabOrder(previous, notes);
        accountGroups->activate();
        const auto work = screen()->availableGeometry();
        const int fixedHeight = layout()->sizeHint().height() - accountScroll->minimumHeight();
        const int firstGroup = credentials.first().group->sizeHint().height();
        const int groupsHeight = multiple
            ? firstGroup + accountGroups->spacing() + credentials.at(1).group->sizeHint().height()
            : firstGroup;
        const int available = qMax(56, work.height() - fixedHeight - 48);
        accountScroll->setFixedHeight(qMin(groupsHeight, available));
        if (isVisible())
        {
            layout()->activate();
            resize(width(), sizeHint().height());
            move(x(), qBound(work.top(), y(), qMax(work.top(), work.bottom() - height() + 1)));
        }
    }

    QList<Memo::Credential> readCredentials() const
    {
        QList<Memo::Credential> result;
        for (const auto &pair : credentials)
        {
            const auto login = pair.login->text();
            const auto password = pair.password->text();
            if (!login.isEmpty() || !password.isEmpty())
                result.append({login, password});
        }
        return result;
    }

    void clearInputs()
    {
        title->clear();
        notes->clear();
        for (auto *field : std::as_const(inputs))
            field->clear();
        for (const auto &pair : std::as_const(credentials))
        {
            pair.login->clear();
            pair.password->clear();
        }
        original = {};
    }

    void submit()
    {
        hideSensitive();
        Record record = original;
        record.type = recordType;
        record.title = title->text().trimmed();
        record.notes = notes->toPlainText();
        for (auto it = inputs.cbegin(); it != inputs.cend(); ++it)
            record.fields.insert(it.key(), it.value()->text());
        if (recordType == Type::Account)
            record.credentials = readCredentials();
        QString message;
        if (record.title.isEmpty())
        {
            title->setFocus();
            setError("请输入便于识别的记录名称。", titleError);
            return;
        }
        else if (record.notes.size() > 400)
        {
            message = "请将备注缩短到 400 个字符以内。";
            notes->setFocus();
        }
        else if (saveRecord(std::move(record), message))
        {
            clearInputs();
            accept();
            return;
        }
        setError(message);
    }

    void setError(const QString &message, QLabel *target = nullptr)
    {
        if (!target)
            target = error;
        target->setText(message);
        target->show();
        QAccessibleEvent announce(target, QAccessible::Alert);
        QAccessible::updateAccessibility(&announce);
    }

    Record original;
    const Type recordType;
    std::function<bool(Record, QString &)> saveRecord;
    QLineEdit *title = nullptr, *visibleInput = nullptr;
    QPlainTextEdit *notes = nullptr;
    QLabel *error = nullptr, *titleError = nullptr;
    QAction *visibleButton = nullptr;
    QString visibleLabel;
    QHash<QString, QLineEdit *> inputs;
    QList<CredentialInputs> credentials;
    QScrollArea *accountScroll = nullptr;
    QVBoxLayout *accountGroups = nullptr;
    QPushButton *addCredential = nullptr;
    QPointer<QDialog> discardDialog;
    QTimer revealTimer;
};

class MemoCredentialEntry final : public QFrame
{
  public:
    MemoCredentialEntry()
    {
        setObjectName("memoCredentialEntry");
        auto *content = new QVBoxLayout(this);
        content->setContentsMargins(10, 8, 10, 10);
        content->setSpacing(PanelStyle::controlGap);
        auto *form = dialogForm(*content);
        login = new QLineEdit;
        login->setObjectName("memoAddLogin");
        login->setMaxLength(160);
        login->setPlaceholderText(loginPlaceholder);
        formField(*form, form->rowCount(), "账号", *login);
        password = passwordInput(*form, "密码", "memoAddPassword");
        password->setPlaceholderText(passwordPlaceholder);
        error = label({}, "memoError");
        error->hide();
        content->addWidget(error);
        auto *buttons = new QHBoxLayout;
        buttons->setSpacing(PanelStyle::controlGap);
        buttons->addStretch();
        cancel = dialogButton(*buttons, "取消");
        save = dialogButton(*buttons, "保存账号", true);
        save->setAutoDefault(false);
        content->addLayout(buttons);
        connect(login, &QLineEdit::returnPressed, password, [this] { password->setFocus(); });
        hide();
    }

    void hidePassword()
    {
        if (password->echoMode() == QLineEdit::Normal)
            password->actions().constFirst()->trigger();
    }

    void reset()
    {
        hidePassword();
        login->clear();
        password->clear();
        error->clear();
        error->hide();
        hide();
    }

    QLineEdit *login;
    QLineEdit *password;
    QLabel *error;
    QPushButton *cancel;
    QPushButton *save;
};

MemoPage::MemoPage(QSettings &settings, QWidget *parent)
    : MemoPage(localVaultPath(), settings,
        [](WId owner, bool password) {
            return password ? Memo::verifyWindowsPassword(owner) : Memo::verifyWindowsHello(owner);
        }, parent)
{
}

MemoPage::MemoPage(QString file, QSettings &preferences, Verifier authenticate, QWidget *parent)
    : QScrollArea(parent), vault(std::move(file)), settings(preferences), policy(Memo::LockPolicy::load(settings)),
      verifier(std::move(authenticate))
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
    main->setContentsMargins(PanelStyle::workspaceInset, 0, PanelStyle::workspaceInset, PanelStyle::workspaceInset);
    main->setSpacing(16);

    auto *locked = PanelStyle::workspaceSurface(*main, 1);
    lockedPane = locked->parentWidget();
    lockedPane->setMinimumHeight(260);
    auto *lockIcon = label({});
    lockIcon->setProperty("memoBadge", int(Glyph::Lock));
    lockIcon->setPixmap(PanelStyle::icon(Glyph::Lock, true).pixmap({48, 48}));
    locked->addStretch();
    locked->addWidget(lockIcon, 0, Qt::AlignHCenter);
    lockedTitle = label({}, "cardName");
    lockedDescription = label({}, "muted");
    locked->addWidget(lockedTitle, 0, Qt::AlignHCenter);
    locked->addWidget(lockedDescription, 0, Qt::AlignHCenter);
    unlock = action("解锁备忘录", Glyph::Unlock, true);
    locked->addWidget(unlock, 0, Qt::AlignHCenter);
    lockedStatus = label({}, "memoStatus");
    lockedStatus->setAlignment(Qt::AlignHCenter);
    locked->addWidget(lockedStatus);
    locked->addStretch();
    connect(unlock, &QPushButton::clicked, this, [this] {
        if (policy.enabled)
            openUnlockDialog();
        else
            openVault(false);
    });

    unlockedPane = new QWidget;
    auto *workspace = new QVBoxLayout(unlockedPane);
    workspace->setContentsMargins(0, 0, 0, 0);
    workspace->setSpacing(14);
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
    lockButton = action("立即锁定", Glyph::Lock);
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
    // Keep the legacy member template readable, but do not offer it as a category.
    for (int i = -1; i <= int(Type::Bank); ++i)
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
    columns->setSpacing(16);
    workspace->addLayout(columns, 1);
    auto *list = PanelStyle::workspaceSurface(*columns, 3);
    listCard = list->parentWidget();
    listCard->setMinimumWidth(180);
    list->setContentsMargins(12, 14, 12, 14);
    list->setSpacing(5);
    auto *listHeader = new QHBoxLayout;
    count = label({}, "muted");
    listHeader->setContentsMargins(5, 0, 5, 0);
    listHeader->addWidget(label("记录", "section"));
    listHeader->addStretch();
    listHeader->addWidget(count);
    deleteSelected = new QPushButton("删除");
    deleteSelected->setObjectName("memoDeleteSelected");
    deleteSelected->setProperty("destructive", true);
    deleteSelected->setProperty("deskAllowTooltip", true);
    deleteSelected->setAccessibleName("删除所选记录");
    deleteSelected->setToolTip("删除所选记录（Delete）");
    deleteSelected->setCursor(Qt::PointingHandCursor);
    deleteSelected->hide();
    listHeader->addWidget(deleteSelected);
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
    records->installEventFilter(this);
    records->setContextMenuPolicy(Qt::CustomContextMenu);
    list->addWidget(records, 1);
    connect(deleteSelected, &QPushButton::clicked, this, [this] { deleteRecord(deleteSelected); });
    auto *recordMenu = new QMenu(records);
    recordMenu->setObjectName("memoRecordMenu");
    auto *removeFromMenu = recordMenu->addAction("删除记录");
    connect(records, &QWidget::customContextMenuRequested, this, [this, recordMenu, removeFromMenu](const QPoint &pos) {
        auto *item = records->itemAt(pos);
        if (!open || capturing || !item)
            return;
        records->setCurrentItem(item);
        removeFromMenu->setData(item->data(Qt::UserRole));
        PanelStyle::styleMenu(*recordMenu);
        recordMenu->popup(records->viewport()->mapToGlobal(pos));
    });
    connect(removeFromMenu, &QAction::triggered, this, [this, removeFromMenu] {
        if (removeFromMenu->data().toUuid() == selected)
            deleteRecord(records);
    });
    emptyPane = new QWidget;
    list->addWidget(emptyPane, 1);
    auto *welcome = new QVBoxLayout(emptyPane);
    welcome->setSpacing(14);
    welcome->addStretch();
    auto *badge = label({});
    badge->setProperty("memoBadge", int(Glyph::Memo));
    badge->setPixmap(PanelStyle::icon(Glyph::Memo, true).pixmap({56, 56}));
    welcome->addWidget(badge, 0, Qt::AlignHCenter);
    empty = label({}, "cardName");
    empty->setAlignment(Qt::AlignCenter);
    welcome->addWidget(empty);
    clearSearch = new QPushButton("清除搜索");
    addEmpty = action("新建记录", Glyph::Add, true);
    welcome->addWidget(clearSearch, 0, Qt::AlignHCenter);
    welcome->addWidget(addEmpty, 0, Qt::AlignHCenter);
    welcome->addStretch();
    connect(clearSearch, &QPushButton::clicked, this, [this] { search->clear(); search->setFocus(); });
    connect(addEmpty, &QPushButton::clicked, this, [this] { editRecord(true); });

    auto *detail = PanelStyle::workspaceSurface(*columns, 7);
    detailCard = detail->parentWidget();
    detail->setContentsMargins(20, 18, 20, 16);
    detail->setSpacing(8);
    back = action("返回列表", Glyph::Previous);
    detail->addWidget(back, 0, Qt::AlignLeft);
    detailLayout = new QVBoxLayout;
    detailLayout->setSpacing(8);
    detail->addLayout(detailLayout, 1);
    connect(back, &QPushButton::clicked, this, [this] {
        hideSensitive();
        if (credentialEntry)
            credentialEntry->reset();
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
    accessStatus = label({}, "muted");
    footer->addWidget(accessStatus);
    feedback = label({}, "memoStatus");
    feedback->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    footer->addWidget(feedback, 1);
    workspace->addLayout(footer);

    for (auto *timer : {&accessTimer, &revealTimer, &clipboardTimer, &feedbackTimer})
        timer->setSingleShot(true);
    accessTimer.setObjectName("memoAccessTimer");
    accessTimer.setParent(this);
    accessTimer.setTimerType(Qt::PreciseTimer);
    connect(&accessTimer, &QTimer::timeout, this, [this] { expireAccess(); });
    connect(&revealTimer, &QTimer::timeout, this, [this] { hideSensitive(); });
    connect(&clipboardTimer, &QTimer::timeout, this, [this] { clearClipboard(); });
    connect(&feedbackTimer, &QTimer::timeout, feedback, &QLabel::clear);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            hideSensitive();
    });
    openVault(false);
}

MemoPage::~MemoPage()
{
    if (clipboardSequence && window()->internalWinId())
        Memo::clearPrivateClipboard(window()->internalWinId(), clipboardSequence);
}

void MemoPage::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    updateLayoutMode();
}

void MemoPage::hideEvent(QHideEvent *event)
{
    hideSensitive();
    QScrollArea::hideEvent(event);
}

bool MemoPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == records && event->type() == QEvent::KeyPress)
    {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Delete && key->modifiers() == Qt::NoModifier)
        {
            if (!key->isAutoRepeat())
                deleteRecord(records);
            return true;
        }
    }
    return QScrollArea::eventFilter(watched, event);
}

void MemoPage::openUnlockDialog()
{
    if (open || verifying || capturing || authDialog)
        return;
    auto *dialog = new QDialog(window());
    authDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const bool appPassword = policy.useAppPassword;
    auto *layout = dialogLayout(*dialog, "memoUnlockDialog", Glyph::Lock, appPassword ? "解锁备忘录" : "使用 Windows 账户解锁");
    auto *card = PanelStyle::workspaceSurface(*layout);
    PrivateField *input = nullptr;
    if (appPassword)
        input = passwordInput(*dialogForm(*card), "备忘录密码", "memoUnlockPassword");
    else
        card->addWidget(label("在 Windows 安全窗口中验证当前登录的账户。"));
    authMessage = label({}, "memoError");
    authMessage->hide();
    card->addWidget(authMessage);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(PanelStyle::controlGap);
    actions->addStretch();
    auto *cancel = dialogButton(*actions, "取消");
    if (!appPassword)
    {
        authFallback = dialogButton(*actions, "使用 Windows 密码");
        connect(authFallback, &QPushButton::clicked, this, [this] { verifyWindows(true); });
    }
    authContinue = dialogButton(*actions, appPassword ? "解锁" : "继续验证", true);
    layout->addLayout(actions);
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(authContinue, &QPushButton::clicked, this, [this, input] {
        if (!input)
        {
            verifyWindows(false);
            return;
        }
        if (!policy.acceptsPassword(input->text()))
        {
            authMessage->setText(input->text().isEmpty() ? "请输入备忘录密码。" : "密码错误，请重试。");
            authMessage->show();
            QAccessibleEvent announce(authMessage, QAccessible::Alert);
            QAccessible::updateAccessibility(&announce);
            input->setFocus();
            input->selectAll();
            return;
        }
        input->clear();
        if (openVault(true) && authDialog)
            authDialog->accept();
    });
    if (input)
        connect(input, &QLineEdit::textEdited, authMessage, &QWidget::hide);
    connect(dialog, &QDialog::finished, this, [this, input](int result) {
        if (input)
            input->clear();
        authDialog = nullptr;
        authMessage = nullptr;
        authContinue = nullptr;
        authFallback = nullptr;
        if (verifying)
            ++request;
        updateLockedControls();
        if (result == QDialog::Accepted)
        {
            auto *target = isVisible() ? static_cast<QWidget *>(search) : static_cast<QWidget *>(lockSetting);
            if (target)
                target->setFocus();
        }
    });
    dialog->setMinimumWidth(appPassword ? 438 : 480);
    (input ? static_cast<QWidget *>(input) : authContinue)->setFocus();
    dialog->open();
}

void MemoPage::verifyWindows(bool usePassword)
{
    if (!authDialog || open || verifying || capturing)
        return;
    verifying = true;
    const auto attempt = ++request;
    authMessage->setText("正在等待 Windows 身份验证…");
    authMessage->show();
    authContinue->setEnabled(false);
    authFallback->setEnabled(false);
    const auto owner = authDialog->winId();
    if (usePassword)
    {
        // The Windows password dialog runs its native modal loop on its owner's thread.
        QTimer::singleShot(0, this, [this, attempt, owner] {
            if (attempt != request)
            {
                verifying = false;
                updateLockedControls();
                return;
            }
            finishVerification(attempt, verifier(owner, true), true);
        });
        return;
    }
    auto result = std::make_shared<Memo::Verification>(Memo::Verification::Unavailable);
    auto *worker = QThread::create([authenticate = verifier, owner, result] {
        *result = authenticate(owner, false);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this, [this, result, attempt] {
        finishVerification(attempt, *result, false);
    });
    worker->start();
}

void MemoPage::finishVerification(quint64 attempt, Memo::Verification result, bool usedPassword)
{
    verifying = false;
    if (attempt != request || capturing || !authDialog)
    {
        updateLockedControls();
        return;
    }
    authContinue->setEnabled(true);
    authFallback->setEnabled(true);
    QString message;
    switch (result)
    {
    case Memo::Verification::Cancelled: message = "已取消 Windows 身份验证。"; break;
    case Memo::Verification::Unavailable:
        message = usedPassword ? "当前无法打开 Windows 密码验证，请稍后重试。" :
            "Windows Hello 当前不可用，可改用 Windows 密码。";
        break;
    case Memo::Verification::Rejected: message = "验证未通过，请使用当前登录的 Windows 账户重试。"; break;
    case Memo::Verification::Verified:
        if (openVault(true) && authDialog)
            authDialog->accept();
        return;
    }
    authMessage->setText(message);
    authMessage->show();
    QAccessibleEvent announce(authMessage, QAccessible::Alert);
    QAccessible::updateAccessibility(&announce);
    (result == Memo::Verification::Unavailable && !usedPassword ? authFallback : authContinue)->setFocus();
}

bool MemoPage::openVault(bool verified)
{
    QString error;
    if (!vault.open(error, policy.enabled && !verified))
    {
        if (authDialog && !error.isEmpty())
        {
            authMessage->setText(error);
            authMessage->show();
        }
        updateLockedControls(error);
        return false;
    }
    open = true;
    if (verified && !vault.records().isEmpty())
        startAccessWindow();
    populateList();
    updateLockedControls();
    return true;
}

void MemoPage::updateLockedControls(const QString &message)
{
    unlockedPane->setVisible(open && !capturing);
    lockedPane->setVisible(!open || capturing);
    lockedTitle->setText(capturing ? "备忘录暂时隐藏" : policy.enabled ? "备忘录已锁定" : "暂时无法打开备忘录");
    lockedDescription->setText(capturing ? "截图或录屏结束后，可继续访问记录。" :
        policy.enabled ? (policy.useAppPassword ? "输入备忘录密码后访问记录。" : "验证当前 Windows 账户后访问记录。") :
        "请检查备忘录存储目录后重试。");
    unlock->setText(policy.enabled ? "解锁备忘录" : "重试");
    unlock->setVisible(!capturing);
    unlock->setEnabled(!verifying && !capturing);
    lockButton->setVisible(policy.enabled && !vault.records().isEmpty());
    accessStatus->setText(!policy.enabled ? "密码锁定已关闭" : vault.records().isEmpty() ?
        "空备忘录可直接使用" : QString("免验证时长 %1 分钟").arg(policy.minutes));
    lockedStatus->setText(capturing ? QString{} : message);
    lockedStatus->setVisible(!lockedStatus->text().isEmpty());
    if (!lockedStatus->text().isEmpty())
    {
        QAccessibleEvent announce(lockedStatus, QAccessible::Alert);
        QAccessible::updateAccessibility(&announce);
    }
    updateSettings();
}

void MemoPage::setCaptureActive(bool active)
{
    if (capturing == active)
        return;
    capturing = active;
    if (capturing)
    {
        ++request;
        hideSensitive();
        if (credentialEntry)
            credentialEntry->reset();
        clearClipboard();
        if (authDialog)
            authDialog->reject();
        if (passwordDialog)
            passwordDialog->reject();
        if (editor && editor->isVisible())
            editor->discardAndClose();
        if (deleteDialog)
            deleteDialog->reject();
    }
    updateLockedControls();
}

bool MemoPage::allowCapture()
{
    if (authDialog || passwordDialog)
        return false;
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
    if (authDialog)
        authDialog->reject();
    if (passwordDialog)
        passwordDialog->reject();
    accessTimer.stop();
    accessWindow.invalidate();
    expireAfterEdit = false;
    if (!open || !policy.enabled || vault.records().isEmpty())
    {
        updateLockedControls();
        return;
    }
    open = false;
    feedbackTimer.stop();
    if (editor)
        editor->discardAndClose();
    if (deleteDialog)
    {
        if (auto *message = deleteDialog->findChild<QLabel *>("memoConfirmationText"))
            message->clear();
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
    updateLockedControls();
    if (isVisible() && unlock->isEnabled())
        unlock->setFocus();
}

void MemoPage::addLockSettings(QVBoxLayout &layout)
{
    auto *card = PanelStyle::workspaceSurface(layout);
    card->addLayout(PanelStyle::sectionHeading("备忘录锁定", Glyph::Lock));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(12);
    card->addLayout(form);
    lockSetting = PanelStyle::toggle("密码锁定");
    lockSetting->setObjectName("memoSettingEnabled");
    lockSetting->setProperty("deskFocusRing", true);
    auto *toggleLabel = label("密码锁定");
    toggleLabel->setBuddy(lockSetting);
    auto *toggleRow = new QHBoxLayout;
    toggleRow->addStretch();
    toggleRow->addWidget(lockSetting);
    form->addRow(toggleLabel, toggleRow);
    methodSetting = PanelStyle::choiceBox();
    methodSetting->setObjectName("memoSettingMethod");
    methodSetting->addItems({"Windows 账户", "备忘录密码"});
    PanelStyle::addWorkspaceField(*form, "解锁方式", *methodSetting);
    timeSetting = new PanelStyle::StepBox;
    timeSetting->setObjectName("memoSettingMinutes");
    timeSetting->setRange(1, 1440);
    timeSetting->setSuffix(" 分钟");
    timeSetting->setKeyboardTracking(false);
    PanelStyle::addWorkspaceField(*form, "免验证时长", *timeSetting);
    auto *footer = new QHBoxLayout;
    settingsStatus = label({}, "muted");
    footer->addWidget(settingsStatus, 1);
    authenticateSetting = new QPushButton("验证后修改");
    changePassword = new QPushButton("修改备忘录密码");
    footer->addWidget(authenticateSetting);
    footer->addWidget(changePassword);
    card->addLayout(footer);
    connect(authenticateSetting, &QPushButton::clicked, this, [this] { openUnlockDialog(); });
    connect(changePassword, &QPushButton::clicked, this, [this] { openPasswordSettings(); });
    connect(lockSetting, &QCheckBox::toggled, this, [this](bool enabled) {
        auto changed = policy;
        changed.enabled = enabled;
        savePolicy(std::move(changed));
    });
    connect(methodSetting, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index == 1 && !policy.hasPassword())
        {
            updateSettings();
            openPasswordSettings();
            return;
        }
        auto changed = policy;
        changed.useAppPassword = index == 1;
        savePolicy(std::move(changed));
    });
    connect(timeSetting, qOverload<int>(&QSpinBox::valueChanged), this, [this](int minutes) {
        auto changed = policy;
        changed.minutes = minutes;
        savePolicy(std::move(changed));
    });
    updateSettings();
}

void MemoPage::updateSettings()
{
    if (!lockSetting)
        return;
    const QSignalBlocker toggleSignals(lockSetting), methodSignals(methodSetting), timeSignals(timeSetting);
    const bool canEdit = !capturing && (open || !policy.enabled);
    lockSetting->setChecked(policy.enabled);
    lockSetting->setEnabled(canEdit);
    methodSetting->setCurrentIndex(policy.useAppPassword ? 1 : 0);
    methodSetting->setEnabled(canEdit);
    timeSetting->setValue(policy.minutes);
    timeSetting->setEnabled(canEdit);
    changePassword->setVisible(policy.useAppPassword && canEdit);
    authenticateSetting->setVisible(!canEdit && !capturing);
    authenticateSetting->setEnabled(!verifying);
    settingsStatus->setText(capturing ? "截图或录屏结束后可更改设置。" : !canEdit ?
        "验证后可更改备忘录的锁定设置。" : policy.enabled ?
        "免验证时间从解锁成功时开始计算。" : "开启锁定后，将使用所选解锁方式。");
}

void MemoPage::savePolicy(Memo::LockPolicy replacement)
{
    if (capturing || (policy.enabled && !open))
    {
        updateSettings();
        return;
    }
    const bool turningOn = !policy.enabled && replacement.enabled;
    if (!replacement.save(settings))
    {
        updateSettings();
        if (settingsStatus)
            settingsStatus->setText("无法保存锁定设置，请检查当前账户的设置权限后重试。");
        return;
    }
    policy = std::move(replacement);
    if (!policy.enabled || turningOn)
        lock();
    else
        rescheduleLock();
    if (!open && !policy.enabled)
        openVault(false);
    updateLockedControls();
}

void MemoPage::openPasswordSettings()
{
    if (capturing || (policy.enabled && !open) || passwordDialog)
        return;
    auto *dialog = new QDialog(window());
    passwordDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = dialogLayout(*dialog, "memoPasswordSettingsDialog", Glyph::Key,
        policy.hasPassword() ? "修改备忘录密码" : "设置备忘录密码");
    auto *card = PanelStyle::workspaceSurface(*layout);
    auto *form = dialogForm(*card);
    auto *first = passwordInput(*form, "新密码", "memoNewPassword");
    auto *second = passwordInput(*form, "确认密码", "memoConfirmPassword");
    card->addWidget(label("至少 8 个字符。", "muted"));
    auto *error = label({}, "memoError");
    error->hide();
    card->addWidget(error);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(PanelStyle::controlGap);
    buttons->addStretch();
    auto *cancel = dialogButton(*buttons, "取消");
    auto *save = dialogButton(*buttons, "保存密码", true);
    layout->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(first, &QLineEdit::textEdited, error, &QWidget::hide);
    connect(second, &QLineEdit::textEdited, error, &QWidget::hide);
    connect(save, &QPushButton::clicked, dialog, [this, dialog, first, second, error] {
        QString message;
        if (first->text().size() < 8 || first->text().trimmed().isEmpty())
        {
            message = "请输入至少 8 个字符的密码。";
            first->setFocus();
        }
        else if (first->text() != second->text())
        {
            message = "两次输入的密码不一致，请重新确认。";
            second->setFocus();
        }
        else
        {
            auto changed = policy;
            if (changed.setPassword(first->text()) && changed.save(settings))
            {
                policy = std::move(changed);
                first->clear();
                second->clear();
                updateLockedControls();
                dialog->accept();
                return;
            }
            message = "无法保存备忘录密码，请稍后重试。";
        }
        error->setText(message);
        error->show();
        QAccessibleEvent announce(error, QAccessible::Alert);
        QAccessible::updateAccessibility(&announce);
    });
    connect(dialog, &QDialog::finished, this, [this, first, second] {
        first->clear();
        second->clear();
        passwordDialog = nullptr;
    });
    dialog->setMinimumWidth(438);
    first->setFocus();
    dialog->open();
}

void MemoPage::startAccessWindow()
{
    accessWindow.start();
    rescheduleLock();
}

void MemoPage::rescheduleLock()
{
    accessTimer.stop();
    if (!policy.enabled || !open || !accessWindow.isValid() || vault.records().isEmpty())
        return;
    const qint64 remaining = qint64(policy.minutes) * 60000 - accessWindow.elapsed();
    if (remaining > 0)
    {
        expireAfterEdit = false;
        accessTimer.start(int(remaining));
    }
    else
        expireAccess();
}

void MemoPage::expireAccess()
{
    if (policy.enabled && editor && editor->isVisible())
    {
        hideSensitive();
        expireAfterEdit = true;
        editor->showLockPending();
        return;
    }
    lock();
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
    deleteSelected->setVisible(hasRecords);
    emptyPane->setVisible(!hasRecords);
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
    narrow = viewport()->width() < 610;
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
    auto addTable = [](QVBoxLayout &layout) {
        auto *frame = new QFrame;
        frame->setObjectName("memoFields");
        auto *table = new QVBoxLayout(frame);
        table->setContentsMargins(10, 4, 6, 4);
        table->setSpacing(0);
        layout.addWidget(frame);
        return table;
    };
    auto addField = [this](QVBoxLayout &table, const Field &field, qsizetype credential, QPushButton *extra = nullptr) {
        if (table.count())
            table.addWidget(PanelStyle::sectionDivider());
        auto *row = new QHBoxLayout;
        row->setSpacing(4);
        row->setContentsMargins(0, 2, 0, 2);
        auto *caption = label(field.label, "muted");
        caption->setMinimumWidth(72);
        row->addWidget(caption);
        const auto text = detailValue(field, credential);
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
            connect(show, &QPushButton::clicked, this, [this, field, credential, value, show] {
                toggleValue(field, credential, *value, *show);
            });
        }
        if (!text.isEmpty())
        {
            auto *copy = iconButton("复制" + field.label, Glyph::Copy);
            row->addWidget(copy);
            connect(copy, &QPushButton::clicked, this, [this, field, credential] { copyValue(field, credential); });
        }
        if (extra)
            row->addWidget(extra);
        if (text.isEmpty())
            row->addStrut(32);
        table.addLayout(row);
    };
    if (record->type == Type::Account)
    {
        addCredentialEntry(*detailLayout);
        auto *groups = new QVBoxLayout;
        groups->setSpacing(PanelStyle::cardGap);
        detailLayout->addLayout(groups);
        const auto count = record->credentials.size();
        for (qsizetype i = 0; i < qMax(qsizetype(1), count); ++i)
        {
            auto *table = addTable(*groups);
            const QString suffix = count > 1 ? QString(" %1").arg(i + 1) : QString{};
            if (i < count)
            {
                auto *removeAccount = iconButton(QString("删除账号 %1").arg(i + 1), Glyph::Delete);
                removeAccount->setObjectName("memoDeleteAccount");
                removeAccount->setProperty("destructive", true);
                addField(*table, {"login", "账号" + suffix}, i, removeAccount);
                addField(*table, {"password", "密码" + suffix, Mask::Hidden}, i);
                connect(removeAccount, &QPushButton::clicked, this, [this, i, source = QPointer<QWidget>(removeAccount)] {
                    const auto *current = currentRecord();
                    if (!open || capturing || !current || current->type != Type::Account ||
                        i >= current->credentials.size() || deleteDialog || editor)
                        return;
                    hideSensitive();
                    const auto id = current->id;
                    const auto pair = current->credentials.at(i);
                    auto *box = confirmationDialog(this, "memoDeleteAccountDialog", Glyph::Warning, "删除账号",
                        QString("删除第 %1 组账号和密码后无法恢复。").arg(i + 1), "确认删除");
                    deleteDialog = box;
                    connect(box, &QDialog::finished, this, [this, id, i, pair, source](int result) {
                        deleteDialog = nullptr;
                        if (!open || capturing)
                            return;
                        if (result != QDialog::Accepted)
                        {
                            if (source && source->isVisible()) source->setFocus();
                            return;
                        }
                        const auto *current = currentRecord();
                        if (!current || current->id != id || i >= current->credentials.size() ||
                            !(current->credentials.at(i) == pair))
                            return;
                        auto updated = *current;
                        updated.credentials.removeAt(i);
                        QString error;
                        if (!vault.save(std::move(updated), error))
                        {
                            showFeedback(error, true);
                            return;
                        }
                        clearClipboard();
                        populateList();
                        showFeedback("账号已删除");
                        if (auto *addAccount = detailCard->findChild<QPushButton *>("memoAddAccount"))
                            addAccount->setFocus();
                    });
                    box->open();
                });
            }
            else
            {
                addField(*table, {"login", "账号" + suffix}, i);
                addField(*table, {"password", "密码" + suffix, Mask::Hidden}, i);
            }
        }
    }
    else
    {
        auto *table = addTable(*detailLayout);
        for (const auto &field : type.fields)
            addField(*table, field, -1);
    }
    auto *notes = label(record->notes.isEmpty() ? "未填写" : record->notes, "memoDetailNotes");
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
    connect(remove, &QPushButton::clicked, this, [this, remove] { deleteRecord(remove); });
    detailLayout->addLayout(footer);
}

void MemoPage::addCredentialEntry(QVBoxLayout &details)
{
    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(label("账号密码", "section"), 1);
    auto *addAccount = action("添加账号", Glyph::Add);
    addAccount->setObjectName("memoAddAccount");
    toolbar->addWidget(addAccount);
    details.addLayout(toolbar);

    auto *entry = new MemoCredentialEntry;
    credentialEntry = entry;
    details.addWidget(entry);
    connect(addAccount, &QPushButton::clicked, this, [this, entry] {
        if (!open || capturing)
            return;
        hideSensitive();
        entry->show();
        entry->login->setFocus();
        ensureWidgetVisible(entry, 0, 8);
    });
    auto cancel = [entry, addAccount] {
        entry->reset();
        addAccount->setFocus();
    };
    connect(entry->cancel, &QPushButton::clicked, entry, cancel);
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), entry);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, entry, cancel);

    const auto submit = [this, draft = QPointer<MemoCredentialEntry>(entry)] {
        // Refreshing the detail view destroys the form and its buttons.
        QTimer::singleShot(0, this, [this, draft] {
            const auto *record = currentRecord();
            if (!draft || !draft->isVisible() || !open || capturing || !record || record->type != Type::Account)
                return;
            draft->hidePassword();
            const Memo::Credential pair{draft->login->text(), draft->password->text()};
            QString message;
            if (pair.login.isEmpty() && pair.password.isEmpty())
            {
                message = "请输入账号或密码。";
                draft->login->setFocus();
            }
            else
            {
                auto updated = *record;
                updated.credentials.append(pair);
                if (vault.save(std::move(updated), message))
                {
                    draft->reset();
                    populateList();
                    showFeedback("账号已添加");
                    if (auto *button = detailCard->findChild<QPushButton *>("memoAddAccount"))
                        button->setFocus();
                    return;
                }
            }
            draft->error->setText(message);
            draft->error->show();
            QAccessibleEvent announce(draft->error, QAccessible::Alert);
            QAccessible::updateAccessibility(&announce);
        });
    };
    connect(entry->save, &QPushButton::clicked, entry, submit);
    connect(entry->password, &QLineEdit::returnPressed, entry, submit);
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
            const bool first = vault.records().isEmpty();
            if (!open || !vault.save(std::move(entry), error))
                return false;
            if (first && policy.enabled)
                startAccessWindow();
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
        updateLockedControls();
        showFeedback("记录已保存");
        if (narrow)
            back->setFocus();
        else
            records->setFocus();
    });
    connect(dialog, &QDialog::finished, this, [this] {
        editor = nullptr;
        if (expireAfterEdit)
            QTimer::singleShot(0, this, [this] { if (expireAfterEdit) lock(); });
    });
    dialog->open();
}

void MemoPage::deleteRecord(QWidget *opener)
{
    const auto *record = currentRecord();
    if (!open || capturing || !record || deleteDialog || editor)
        return;
    hideSensitive();
    const auto id = record->id;
    auto *box = confirmationDialog(this, "memoDeleteDialog", Glyph::Warning, "删除记录",
        QString("「%1」删除后无法恢复。").arg(record->title), "确认删除");
    deleteDialog = box;
    connect(box, &QDialog::finished, this, [this, id, source = QPointer<QWidget>(opener)](int result) {
        deleteDialog = nullptr;
        if (!open || capturing)
            return;
        if (source && source->isVisible())
            source->setFocus();
        if (result != QDialog::Accepted)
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
        if (vault.records().isEmpty())
        {
            accessTimer.stop();
            accessWindow.invalidate();
        }
        updateLockedControls();
        showFeedback("记录已删除");
        if (records->isVisible())
            records->setFocus();
        else if (clearSearch->isVisible())
            clearSearch->setFocus();
        else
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
    if (credentialEntry)
        credentialEntry->hidePassword();
}

QString MemoPage::detailValue(const Field &field, qsizetype credential) const
{
    const auto *record = currentRecord();
    if (!open || !record)
        return {};
    if (credential < 0)
        return fieldValue(*record, field.key);
    if (credential >= record->credentials.size())
        return {};
    const auto &pair = record->credentials.at(credential);
    return QLatin1StringView(field.key) == "login" ? pair.login : pair.password;
}

void MemoPage::toggleValue(const Field &field, qsizetype credential, QLabel &value, QPushButton &button)
{
    const auto text = detailValue(field, credential);
    const bool wasRevealed = revealedValue == &value;
    hideSensitive();
    if (text.isEmpty() || wasRevealed)
        return;
    maskedText = value.text();
    revealLabel = field.label;
    revealedValue = &value;
    revealButton = &button;
    value.setText(text);
    setRevealLabel(button, revealLabel, true);
    privacy->setText("显示中 · 15 秒后隐藏");
    revealTimer.start(privateMs);
}

void MemoPage::copyValue(const Field &field, qsizetype credential)
{
    const auto text = detailValue(field, credential);
    if (text.isEmpty())
        return;
    const auto sequence = Memo::copyPrivateText(window()->winId(), text);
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
