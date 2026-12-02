#include "preview.h"
#include "panelstyle.h"
#include <limits>
#include <mfapi.h>
#include <mfplay.h>
#include <optional>
#include <utility>
#include <windows.h>
#include <wrl/implements.h>

using Microsoft::WRL::ComPtr;

namespace
{
constexpr qint64 ticksPerSecond = 10000000;
constexpr int timelineSteps = 10000;

std::optional<qint64> mediaTime(HRESULT result, PROPVARIANT &value)
{
    std::optional<qint64> time;
    if (SUCCEEDED(result))
    {
        if (value.vt == VT_I8 && value.hVal.QuadPart >= 0)
            time = value.hVal.QuadPart;
        else if (value.vt == VT_UI8 && value.uhVal.QuadPart <= std::numeric_limits<qint64>::max())
            time = qint64(value.uhVal.QuadPart);
    }
    PropVariantClear(&value);
    return time;
}

QString clockText(qint64 seconds)
{
    if (seconds >= 3600)
        return QString("%1:%2:%3").arg(seconds / 3600).arg(seconds / 60 % 60, 2, 10, QChar('0'))
            .arg(seconds % 60, 2, 10, QChar('0'));
    return QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
}

class VideoSurface final : public QWidget
{
    QString message = "正在读取录像…";

  public:
    IMFPMediaPlayer *player = nullptr;
    VideoSurface()
    {
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_NoSystemBackground);
        setMinimumSize(240, 135);
        setAccessibleName("录像画面");
        setAccessibleDescription(message);
    }

    void setMessage(QString text)
    {
        message = std::move(text);
        setAccessibleDescription(message);
        update();
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        if (message.isEmpty() && player && SUCCEEDED(player->UpdateVideo()))
            return;
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#121a26"));
        painter.setPen(QColor("#cbd8e8"));
        painter.drawText(rect().adjusted(16, 10, -16, -10), Qt::AlignCenter | Qt::TextWordWrap, message);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (message.isEmpty() && player)
            player->UpdateVideo();
    }
};

class Timeline final : public QSlider
{
    qreal dragOffset = 0;

    int valueAt(qreal x) const
    {
        QStyleOptionSlider option;
        initStyleOption(&option);
        const auto groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        const auto handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const int span = qMax(1, groove.width() - handle.width());
        const int offset = qRound(x - groove.left() - handle.width() / 2.0);
        return QStyle::sliderValueFromPosition(minimum(), maximum(), qBound(0, offset, span), span, option.upsideDown);
    }

  public:
    Timeline() : QSlider(Qt::Horizontal)
    {
        setObjectName("previewTimeline");
        setAccessibleName("播放进度");
        setAccessibleDescription("点击或拖动进度条跳转，也可使用左右方向键。");
        setTracking(false);
        setRange(0, timelineSteps);
        setMinimumHeight(24);
        setCursor(Qt::PointingHandCursor);
    }

  protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            QSlider::mousePressEvent(event);
            return;
        }
        QStyleOptionSlider option;
        initStyleOption(&option);
        const auto handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const bool onHandle = handle.contains(event->position().toPoint());
        dragOffset = onHandle ? event->position().x() - handle.center().x() : 0;
        setSliderDown(true);
        if (!onHandle)
            setSliderPosition(valueAt(event->position().x()));
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (isSliderDown())
            setSliderPosition(valueAt(event->position().x() - dragOffset));
        else
            QSlider::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && isSliderDown())
        {
            setSliderDown(false);
            event->accept();
        }
        else
            QSlider::mouseReleaseEvent(event);
    }
};

class PlayerEvents final : public Microsoft::WRL::RuntimeClass<
                               Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                               IMFPMediaPlayerCallback>
{
  public:
    std::function<void(MFP_EVENT_HEADER *)> receive;

    void STDMETHODCALLTYPE OnMediaPlayerEvent(MFP_EVENT_HEADER *event) override
    {
        if (receive)
            receive(event);
    }
};

class RecordingPreview final : public QDialog
{
    VideoSurface *surface = new VideoSurface;
    Timeline *timeline = new Timeline;
    QPushButton *play = new QPushButton("播放");
    QLabel *time = new QLabel;
    QTimer refresh;
    ComPtr<PlayerEvents> events;
    ComPtr<IMFPMediaPlayer> player;
    qint64 length = 0, position = 0;
    bool ready = false, playing = false, ended = false;
    std::optional<qint64> pendingSeek, queuedSeek;

    qint64 timeAt(int value) const
    {
        return qint64(length * (double(value) / timelineSteps));
    }

    void showTime(qint64 displayed)
    {
        const qint64 total = length / ticksPerSecond + (length % ticksPerSecond != 0);
        const qint64 current = length > 0 && displayed >= length ? total : displayed / ticksPerSecond;
        time->setText(clockText(current) + " / " + (length > 0 ? clockText(total) : QString("—:—")));
    }

    void updateControls()
    {
        const bool seekable = ready && length > 0;
        timeline->setEnabled(seekable);
        if (seekable)
        {
            const int step = qRound(qBound(1.0, double(ticksPerSecond) * timelineSteps / length, double(timelineSteps)));
            timeline->setSingleStep(step);
            timeline->setPageStep(qMin(timelineSteps, 5 * step));
        }
        const qint64 shown = timeline->isSliderDown() ? timeAt(timeline->sliderPosition()) :
            queuedSeek.value_or(pendingSeek.value_or(position));
        if (seekable && !timeline->isSliderDown())
        {
            const QSignalBlocker block(timeline);
            timeline->setValue(qRound(timelineSteps * (double(qBound(qint64(0), shown, length)) / length)));
        }
        showTime(shown);
        play->setEnabled(ready);
        const QString label = playing ? "暂停" : ended ? "重播" : "播放";
        if (play->text() != label || play->icon().isNull())
        {
            play->setText(label);
            play->setIcon(PanelStyle::icon(playing ? PanelStyle::Glyph::Pause :
                                         ended ? PanelStyle::Glyph::Refresh : PanelStyle::Glyph::Play, false, Qt::white));
        }
    }

    void updatePlayback()
    {
        PROPVARIANT value{};
        if (!length)
            length = mediaTime(player->GetDuration(MFP_POSITIONTYPE_100NS, &value), value).value_or(0);
        if (!ended && !pendingSeek)
            position = mediaTime(player->GetPosition(MFP_POSITIONTYPE_100NS, &value), value).value_or(position);
        updateControls();
    }

    void seekTo(qint64 target)
    {
        if (!ready || !length)
            return;
        if (pendingSeek)
            queuedSeek = target;
        else
        {
            PROPVARIANT value{};
            value.vt = VT_I8;
            value.hVal.QuadPart = qMin(target, length - 1);
            if (SUCCEEDED(player->SetPosition(MFP_POSITIONTYPE_100NS, &value)))
            {
                pendingSeek = target;
                ended = false;
            }
        }
        updateControls();
    }

    void togglePlayback()
    {
        if (!ready)
            return;
        if (FAILED(playing ? player->Pause() : player->Play()))
            unavailable();
    }

    void onPlayerEvent(MFP_EVENT_HEADER *event)
    {
        if (event->eEventType == MFP_EVENT_TYPE_POSITION_SET)
        {
            if (SUCCEEDED(event->hrEvent) && pendingSeek)
            {
                position = *pendingSeek;
                ended = false;
            }
            pendingSeek.reset();
            if (const auto next = std::exchange(queuedSeek, std::nullopt))
                seekTo(*next);
            updatePlayback();
            return;
        }
        if (FAILED(event->hrEvent))
        {
            unavailable();
            return;
        }
        switch (event->eEventType)
        {
        case MFP_EVENT_TYPE_MEDIAITEM_CREATED: {
            auto *item = MFP_GET_MEDIAITEM_CREATED_EVENT(event)->pMediaItem;
            PROPVARIANT value{};
            length = mediaTime(item->GetDuration(MFP_POSITIONTYPE_100NS, &value), value).value_or(0);
            if (FAILED(player->SetMediaItem(item)))
                unavailable();
            break;
        }
        case MFP_EVENT_TYPE_MEDIAITEM_SET:
            ready = true;
            surface->setMessage("点击播放预览录像");
            updatePlayback();
            break;
        case MFP_EVENT_TYPE_PLAY:
            playing = true;
            ended = false;
            surface->setMessage({});
            refresh.start();
            updatePlayback();
            break;
        case MFP_EVENT_TYPE_PAUSE:
            playing = false;
            refresh.stop();
            updatePlayback();
            break;
        case MFP_EVENT_TYPE_PLAYBACK_ENDED:
            ended = true;
            playing = false;
            position = length > 0 ? length : position;
            refresh.stop();
            updateControls();
            break;
        default:
            break;
        }
    }

  public:
    RecordingPreview(const QFileInfo &file, QWidget *parent) : QDialog(parent)
    {
        setObjectName("recordingPreview");
        setWindowTitle("录制预览");
        setWindowFlag(Qt::WindowMaximizeButtonHint);
        const QSize work = (parent ? parent->screen() : QGuiApplication::primaryScreen())->availableGeometry().size();
        resize(QSize(900, 640).boundedTo(work - QSize(48, 48)));
        PanelStyle::styleDialog(*this);
        const bool dark = PanelStyle::darkTheme();
        setStyleSheet(styleSheet() + QString(
            "QFrame#previewControls{background:%1;border:1px solid %2;border-radius:12px;}"
            "QDialog#recordingPreview QPushButton#accent:enabled{background:#2359ba;border-color:#2359ba;color:white;}"
            "QDialog#recordingPreview QPushButton#accent:enabled:hover{background:#1c4b9e;}"
            "QDialog#recordingPreview QPushButton#accent:enabled:pressed{background:#163b80;}"
            "QDialog#recordingPreview QPushButton#accent:enabled:focus{border-color:#cde2ff;}"
            "QLabel#previewTime{color:%3;font-family:Consolas;font-size:14px;}"
            "QSlider#previewTimeline{border:1px solid transparent;border-radius:6px;}"
            "QSlider#previewTimeline:focus{border-color:%4;}"
            "QSlider#previewTimeline::groove:horizontal{height:5px;margin:0 8px;background:%2;border-radius:2px;}"
            "QSlider#previewTimeline::sub-page:horizontal{background:%4;border-radius:2px;}"
            "QSlider#previewTimeline::handle:horizontal{width:13px;margin:-5px 0;border:1px solid %1;border-radius:7px;background:%4;}"
            "QSlider#previewTimeline::handle:horizontal:disabled{background:%2;}")
            .arg(dark ? "#293543" : "#ffffff", dark ? "#566680" : "#c5d3e1",
                 dark ? "#e9f1fc" : "#25364a", dark ? "#98bfff" : "#285bb0"));

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 12, 16, 16);
        layout->setSpacing(10);
        auto *title = new QLabel(file.fileName());
        title->setObjectName("section");
        title->setTextFormat(Qt::PlainText);
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        title->setToolTip(file.fileName());
        title->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(title);
        layout->addWidget(surface, 1);

        auto *controls = new QFrame;
        controls->setObjectName("previewControls");
        auto *tools = new QVBoxLayout(controls);
        tools->setContentsMargins(12, 6, 12, 10);
        tools->setSpacing(4);
        tools->addWidget(timeline);
        auto *actions = new QHBoxLayout;
        actions->setSpacing(8);
        tools->addLayout(actions);
        play->setObjectName("accent");
        play->setFixedWidth(86);
        play->setMinimumHeight(34);
        actions->addWidget(play);
        time->setObjectName("previewTime");
        actions->addWidget(time);
        actions->addStretch();
        auto *folder = new QPushButton("打开目录");
        auto *system = new QPushButton("系统播放器");
        actions->addWidget(folder);
        actions->addWidget(system);
        layout->addWidget(controls);

        for (auto *button : {play, folder, system})
            button->setAutoDefault(false);
        connect(folder, &QPushButton::clicked, this,
                [file] { QDesktopServices::openUrl(QUrl::fromLocalFile(file.absolutePath())); });
        connect(system, &QPushButton::clicked, this,
                [file] { QDesktopServices::openUrl(QUrl::fromLocalFile(file.absoluteFilePath())); });
        connect(play, &QPushButton::clicked, this, &RecordingPreview::togglePlayback);
        connect(timeline, &QSlider::sliderMoved, this, [this](int value) { showTime(timeAt(value)); });
        connect(timeline, &QSlider::valueChanged, this, [this](int value) { seekTo(timeAt(value)); });
        refresh.setInterval(100);
        connect(&refresh, &QTimer::timeout, this, &RecordingPreview::updatePlayback);
        updateControls();
    }

    ~RecordingPreview() override
    {
        refresh.stop();
        if (events)
            events->receive = {};
        surface->player = nullptr;
        if (player)
            player->Shutdown();
    }

    void load(const QString &path)
    {
        events = Microsoft::WRL::Make<PlayerEvents>();
        if (!events || FAILED(MFPCreateMediaPlayer(nullptr, FALSE, 0, events.Get(),
                                                  reinterpret_cast<HWND>(surface->winId()), &player)))
        {
            unavailable();
            return;
        }
        events->receive = [this](MFP_EVENT_HEADER *event) { onPlayerEvent(event); };
        surface->player = player.Get();
        const QString native = QDir::toNativeSeparators(path);
        if (FAILED(player->CreateMediaItemFromURL(reinterpret_cast<const wchar_t *>(native.utf16()), FALSE, 0, nullptr)))
            unavailable();
    }

    void unavailable()
    {
        ready = playing = ended = false;
        pendingSeek.reset();
        queuedSeek.reset();
        refresh.stop();
        surface->setMessage("无法在此预览录像，请使用系统播放器");
        updateControls();
    }

  protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Space && play->isEnabled())
            play->click();
        else
            QDialog::keyPressEvent(event);
    }
};
} // namespace

void previewRecording(const QString &path, QWidget *parent)
{
    const QFileInfo file(path);
    if (!file.isFile())
    {
        PanelStyle::information(parent, "录制预览", "录像文件已被移动或删除。");
        return;
    }

    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto closeCom = qScopeGuard([co] {
        if (SUCCEEDED(co))
            CoUninitialize();
    });
    const bool mediaStarted = SUCCEEDED(MFStartup(MF_VERSION));
    const auto closeMedia = qScopeGuard([mediaStarted] {
        if (mediaStarted)
            MFShutdown();
    });
    RecordingPreview preview(file, parent);
    if (mediaStarted)
        preview.load(file.absoluteFilePath());
    else
        preview.unavailable();
    preview.exec();
}
