#include "preview.h"
#include "panelstyle.h"
#include <mfapi.h>
#include <mfplay.h>
#include <windows.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
class VideoSurface : public QWidget
{
  public:
    IMFPMediaPlayer *player = nullptr;
    VideoSurface()
    {
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_NoSystemBackground);
        setMinimumSize(240, 135);
    }

  protected:
    void paintEvent(QPaintEvent *) override
    {
        if (player && SUCCEEDED(player->UpdateVideo()))
            return;
        QPainter p(this);
        p.fillRect(rect(), QColor("#20232c"));
    }
    void resizeEvent(QResizeEvent *e) override
    {
        QWidget::resizeEvent(e);
        if (player)
            player->UpdateVideo();
    }
};
static QString clockText(qint64 sec)
{
    return QString("%1:%2").arg(sec / 60).arg(sec % 60, 2, 10, QChar('0'));
}
void previewRecording(const QString &path, QWidget *parent)
{
    if (!QFileInfo(path).isFile())
    {
        QMessageBox::information(parent, "录制预览", "录像文件已被移动或删除。");
        return;
    }
    QDialog dlg(parent);
    dlg.setWindowTitle("录制预览");
    dlg.resize(728, 482);
    dlg.setStyleSheet(PanelStyle::stylesheet());
    auto *col = new QVBoxLayout(&dlg);
    col->setContentsMargins(18, 14, 18, 14);
    col->setSpacing(12);
    auto *title = new QLabel(QFileInfo(path).fileName());
    title->setObjectName("section");
    title->setWordWrap(true);
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    col->addWidget(title);
    auto *surface = new VideoSurface;
    col->addWidget(surface, 1);
    auto *controls = new QHBoxLayout;
    col->addLayout(controls);
    auto *play = new QPushButton("播放");
    play->setObjectName("accent");
    play->setMinimumWidth(54);
    controls->addWidget(play);
    auto *seek = new QSlider(Qt::Horizontal);
    seek->setRange(0, 1000);
    seek->setAccessibleName("播放进度");
    controls->addWidget(seek, 1);
    auto *time = new QLabel("0:00");
    time->setObjectName("muted");
    controls->addWidget(time);
    auto *folder = new QPushButton("打开目录");
    auto *tools = new QHBoxLayout;
    col->addLayout(tools);
    tools->addStretch();
    tools->addWidget(folder);
    QObject::connect(folder, &QPushButton::clicked, &dlg,
                     [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
    auto openExternal = [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); };
    auto *system = new QPushButton("系统播放器");
    tools->addWidget(system);
    QObject::connect(system, &QPushButton::clicked, &dlg, openExternal);
    dlg.show();
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool mf = SUCCEEDED(MFStartup(MF_VERSION));
    ComPtr<IMFPMediaPlayer> player;
    QString file = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (mf)
        MFPCreateMediaPlayer(reinterpret_cast<const wchar_t *>(file.utf16()), FALSE, 0, nullptr,
                             reinterpret_cast<HWND>(surface->winId()), &player);
    QTimer refresh;
    qint64 length = 0;
    if (player)
    {
        surface->player = player.Get();
        PROPVARIANT d{};
        if (SUCCEEDED(player->GetDuration(MFP_POSITIONTYPE_100NS, &d)) && d.vt == VT_I8)
            length = d.hVal.QuadPart;
        PropVariantClear(&d);
        auto update = [&] {
            MFP_MEDIAPLAYER_STATE state{};
            PROPVARIANT v{};
            qint64 pos = 0;
            player->GetState(&state);
            if (SUCCEEDED(player->GetPosition(MFP_POSITIONTYPE_100NS, &v)) && v.vt == VT_I8)
                pos = v.hVal.QuadPart;
            PropVariantClear(&v);
            if (!seek->isSliderDown() && length)
                seek->setValue(int(1000 * pos / length));
            play->setText(state == MFP_MEDIAPLAYER_STATE_PLAYING ? "暂停" : "播放");
            time->setText(clockText(pos / 10000000) + " / " + clockText(length / 10000000));
        };
        QObject::connect(play, &QPushButton::clicked, &dlg, [&] {
            MFP_MEDIAPLAYER_STATE state{};
            player->GetState(&state);
            if (state == MFP_MEDIAPLAYER_STATE_PLAYING)
                player->Pause();
            else
                player->Play();
        });
        QObject::connect(seek, &QSlider::valueChanged, &dlg, [&](int value) {
            if (!seek->hasFocus() || seek->isSliderDown() || refresh.property("updating").toBool())
                return;
            PROPVARIANT v{};
            v.vt = VT_I8;
            v.hVal.QuadPart = length * value / 1000;
            player->SetPosition(MFP_POSITIONTYPE_100NS, &v);
        });
        QObject::connect(seek, &QSlider::sliderReleased, &dlg, [&] {
            PROPVARIANT v{};
            v.vt = VT_I8;
            v.hVal.QuadPart = length * seek->value() / 1000;
            player->SetPosition(MFP_POSITIONTYPE_100NS, &v);
        });
        QObject::connect(&refresh, &QTimer::timeout, &dlg, [&, update] {
            refresh.setProperty("updating", true);
            update();
            refresh.setProperty("updating", false);
        });
        player->Pause();
        update();
        refresh.start(180);
    }
    else
    {
        surface->hide();
        seek->hide();
        play->hide();
        time->setText("当前设备可使用系统播放器预览");
        dlg.resize(540, 115);
    }
    dlg.exec();
    refresh.stop();
    surface->player = nullptr;
    if (player)
    {
        player->Shutdown();
        player.Reset();
    }
    if (mf)
        MFShutdown();
    if (SUCCEEDED(co))
        CoUninitialize();
}
