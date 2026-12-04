#include "mainwindow.h"
#include "plugins/builtinplugins.h"
#include "recording/worker.h"
#include "ui/panelstyle.h"
#include <QApplication>
#include <QDir>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <iterator>
#include <memory>
#include <windows.h>

unsigned int showPanelMessage()
{
    static const UINT message = RegisterWindowMessageW(L"DeskTools.ScreenDesk.ShowPanel.5643");
    return message;
}

namespace
{
using WindowsHandle = std::unique_ptr<void, decltype(&CloseHandle)>;

static QIcon appIcon()
{
    QPixmap image(256, 256);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(4, 4);
    QLinearGradient fill(6, 0, 58, 64);
    fill.setColorAt(0, QColor("#548afa"));
    fill.setColorAt(1, QColor("#2349c5"));
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(QRectF(2, 2, 60, 60), 17, 17);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath corners;
    for (QPointF point : {QPointF(16, 19), QPointF(48, 19), QPointF(16, 45), QPointF(48, 45)})
    {
        corners.moveTo(point + QPointF(point.x() < 32 ? 8 : -8, 0));
        corners.lineTo(point);
        corners.lineTo(point + QPointF(0, point.y() < 32 ? 8 : -8));
    }
    p.drawPath(corners);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(32, 32), 5, 5);
    return QIcon(image);
}

bool isOtherVersion(DWORD processId)
{
    const WindowsHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId), CloseHandle);
    if (!process)
        return false;

    wchar_t path[32768];
    DWORD length = static_cast<DWORD>(std::size(path));
    if (!QueryFullProcessImageNameW(process.get(), 0, path, &length))
        return false;
    const QString executable = QDir::fromNativeSeparators(QString::fromWCharArray(path, length));
    return executable.compare(QCoreApplication::applicationFilePath(), Qt::CaseInsensitive) != 0;
}

void showExistingInstance()
{
    HWND window = FindWindowW(nullptr, L"简助手");
    if (!window)
        window = FindWindowW(nullptr, L"屏幕工具");
    if (!window)
        return;

    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (isOtherVersion(processId))
    {
        PanelStyle::information(nullptr, "简助手",
                                "另一版本正在运行。请先从系统托盘退出旧版，再打开此版本。");
        return;
    }

    AllowSetForegroundWindow(processId);
    PostMessageW(window, showPanelMessage(), 0, 0);
}
} // namespace

int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 2 && QByteArray(argv[1]) == "--record-worker")
    {
        QCoreApplication worker(argc, argv);
        return recordingWorker(worker);
    }

    QApplication app(argc, argv);
    app.setOrganizationName("DeskTools");
    app.setApplicationName("ScreenDesk");
    app.setApplicationDisplayName("简助手");
    app.setApplicationVersion(QStringLiteral(DESKTOOLS_VERSION));
    app.setWindowIcon(appIcon());
    app.setStyle("Fusion");
    app.setFont(PanelStyle::interfaceFont(QSettings().value(PanelStyle::interfaceFontKey).toString()));

    const auto arguments = app.arguments();
    if (arguments.value(1) == "--builtin-plugin")
        return runBuiltinPlugin(arguments.value(2), arguments.value(3) == "dark",
                                arguments.value(4) == "--data-dir" ? arguments.value(5) : QString{},
                                arguments.value(6) == "--qinglan" ? QStringLiteral("qinglan") :
                                    arguments.value(6) == "--theme-style" ? arguments.value(7) : QString{},
                                arguments.value(8) == "--soft-glow");

    app.setQuitOnLastWindowClosed(false);
    const bool startup = arguments.contains("--startup");
    const HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DeskTools.ScreenDesk.5643");
    const bool alreadyRunning = mutex && GetLastError() == ERROR_ALREADY_EXISTS;
    const WindowsHandle instance(mutex, CloseHandle);
    if (alreadyRunning)
    {
        if (!startup)
            showExistingInstance();
        return 0;
    }

    return runMainWindow(app, startup);
}
