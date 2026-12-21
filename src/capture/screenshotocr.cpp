#include "screenshotocr.h"
#include "ui/panelstyle.h"
#include <QBuffer>
#include <QDir>
#include <QThread>
#include <memory>
#include <windows.h>

ScreenshotOcrDialog::ScreenshotOcrDialog(QImage image, QWidget *owner)
    : QDialog(owner, Qt::Dialog | Qt::WindowStaysOnTopHint)
{
    setObjectName("panel");
    setWindowTitle("提取文字");
    setWindowModality(Qt::ApplicationModal);
    setAttribute(Qt::WA_QuitOnClose, false);
    PanelStyle::roundWindow(*this, 16);
    PanelStyle::styleDialog(*this);

    auto *layout = new QVBoxLayout(this);
    constexpr int inset = PanelStyle::panelShadowMargin + 20;
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(16);

    auto *header = new QHBoxLayout;
    header->setSpacing(12);
    auto *icon = new QLabel;
    icon->setPixmap(PanelStyle::icon(PanelStyle::Glyph::TextScan, true).pixmap(QSize(40, 40), devicePixelRatioF()));
    header->addWidget(icon);
    auto *title = new QLabel(windowTitle());
    title->setObjectName("featureName");
    header->addWidget(title, 1);
    layout->addLayout(header);

    auto *card = PanelStyle::surfaceCard();
    auto *body = new QVBoxLayout(card);
    body->setContentsMargins(16, 12, 16, 16);
    body->setSpacing(8);
    auto *summary = new QHBoxLayout;
    auto *resultLabel = new QLabel("识别结果");
    resultLabel->setObjectName("section");
    summary->addWidget(resultLabel, 1);
    feedback = new QLabel;
    feedback->setObjectName("muted");
    summary->addWidget(feedback);
    body->addLayout(summary);

    resultPages = new QStackedWidget;
    auto *state = new QWidget;
    auto *stateLayout = new QVBoxLayout(state);
    stateLayout->setContentsMargins(12, 8, 12, 8);
    stateLayout->setSpacing(8);
    stateLayout->addStretch();
    activity = PanelStyle::activityIndicator();
    stateLayout->addWidget(activity, 0, Qt::AlignHCenter);
    status = new QLabel("正在准备本地识别…");
    status->setObjectName("ocrStatus");
    status->setTextFormat(Qt::PlainText);
    status->setAlignment(Qt::AlignCenter);
    status->setWordWrap(true);
    stateLayout->addWidget(status);
    detail = new QLabel;
    detail->setObjectName("muted");
    detail->setTextFormat(Qt::PlainText);
    detail->setAlignment(Qt::AlignCenter);
    detail->setWordWrap(true);
    detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    detail->hide();
    stateLayout->addWidget(detail);
    stateLayout->addStretch();
    resultPages->addWidget(state);

    text = new QPlainTextEdit;
    text->setObjectName("ocrResult");
    text->setAccessibleName(resultLabel->text());
    text->setReadOnly(true);
    text->setTabChangesFocus(true);
    text->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    resultPages->addWidget(text);
    body->addWidget(resultPages, 1);
    layout->addWidget(card, 1);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch();
    auto *back = new QPushButton("返回截图");
    back->setAutoDefault(false);
    connect(back, &QPushButton::clicked, this, &QDialog::reject);
    actions->addWidget(back);
    copy = new QPushButton("复制全部");
    copy->setObjectName("accent");
    copy->setIcon(PanelStyle::icon(PanelStyle::Glyph::Copy,false,PanelStyle::tokens().accentInk));
    copy->setAutoDefault(false);
    copy->setEnabled(false);
    connect(copy, &QPushButton::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(text->toPlainText());
        feedback->setText("已复制全部文字");
    });
    actions->addWidget(copy);
    layout->addLayout(actions);
    QWidget::setTabOrder(text, back);
    QWidget::setTabOrder(back, copy);
    back->setFocus();

    const auto *screen = owner ? owner->screen() : QGuiApplication::primaryScreen();
    if (screen)
    {
        const QRect work = screen->availableGeometry().adjusted(12, 12, -12, -12);
        const auto area = owner ? owner->property("captureBounds").toRect() : QRect();
        const int left = area.left() - work.left(), right = work.right() - area.right();
        const bool beside = area.isValid() && qMax(left,right) >= 376;
        resize(QSize(beside ? 372 : 540, 428).boundedTo(work.size()));
        if (beside)
            move(right >= left ? area.right()+4 : area.left()-width()-4,
                 qBound(work.top(),area.top()-PanelStyle::panelShadowMargin,qMax(work.top(),work.bottom()-height()+1)));
        else
            move(work.center()-rect().center());
    }
    if (auto *capturePanel = qobject_cast<QDialog *>(owner))
        connect(capturePanel, &QDialog::finished, this, &QDialog::reject);
    for (auto *display : QGuiApplication::screens())
        connect(display, &QScreen::geometryChanged, this, &QDialog::reject);
    connect(qApp, &QGuiApplication::screenAdded, this, &QDialog::reject);
    connect(qApp, &QGuiApplication::screenRemoved, this, &QDialog::reject);

    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            showError("无法启动内置识别引擎，请重新打开简助手或修复安装。");
    });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus reason) {
        if (reason != QProcess::NormalExit || code != 0)
        {
            showError("可返回截图后重试。");
            return;
        }
        const auto extracted = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        activity->hide();
        if (extracted.isEmpty())
        {
            status->setText("未识别到文字");
            detail->setText("请检查截图中是否有清晰的文字。");
            detail->show();
            return;
        }
        text->setPlainText(extracted);
        resultPages->setCurrentWidget(text);
        feedback->setText("识别完成");
        copy->setEnabled(true);
    });
    recognize(std::move(image));
}

ScreenshotOcrDialog::~ScreenshotOcrDialog()
{
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning)
    {
        process.kill();
        process.waitForFinished(1000);
    }
}

void ScreenshotOcrDialog::showError(const QString &message)
{
    activity->hide();
    status->setText("提取失败");
    detail->setText(message);
    detail->show();
}

void ScreenshotOcrDialog::recognize(QImage image)
{
    const QDir runtime(QCoreApplication::applicationDirPath() + "/ocr");
    if (!runtime.exists("tessdata/chi_sim.traineddata") || !runtime.exists("tessdata/eng.traineddata"))
    {
        showError("缺少内置识别语言包，请重新打开简助手或修复安装。");
        return;
    }
    process.setProgram(runtime.filePath("tesseract.exe"));
    process.setWorkingDirectory(runtime.absolutePath());
    auto png = std::make_shared<QByteArray>();
    auto *encoder = QThread::create([snapshot = std::move(image), png] {
        QBuffer bytes(png.get());
        if (!bytes.open(QIODevice::WriteOnly) || !snapshot.save(&bytes, "PNG"))
            png->clear();
    });
    connect(encoder, &QThread::finished, encoder, &QObject::deleteLater);
    connect(encoder, &QThread::finished, this, [this, png] {
        if (png->isEmpty())
        {
            showError("无法读取截图图像，请重新截图。");
            return;
        }
        status->setText("正在本地识别…");
        process.setArguments({"stdin", "stdout", "--tessdata-dir", "tessdata", "-l", "chi_sim+eng"});
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW;
        });
        connect(&process, &QProcess::started, this, [this, png] {
            process.write(*png);
            process.closeWriteChannel();
            png->clear();
        });
        process.start();
    });
    encoder->start();
}
