#include "builtinplugins.h"
#include "ui/panelstyle.h"
#include <windows.h>

int main(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto instance = CreateMutexW(nullptr, FALSE, L"Local\\DeskTools.Plugin.file-search");
    if (instance && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        if (const auto window = FindWindowW(nullptr, L"文件快速搜索"))
        {
            if (IsIconic(window))
                ShowWindow(window, SW_RESTORE);
            SetForegroundWindow(window);
        }
        CloseHandle(instance);
        return 0;
    }

    QApplication app(argc, argv);
    app.setApplicationDisplayName("文件快速搜索");
    app.setWindowIcon(PanelStyle::icon(PanelStyle::Glyph::Search, true));
    app.setStyle("Fusion");
    app.setFont(QFont("Microsoft YaHei UI", 10));
    const auto args = app.arguments();
    const auto option = [&args](const QString &name) {
        const auto index = args.indexOf(name, 1);
        return index < 0 ? QString{} : args.value(index + 1);
    };
    const auto theme = option("--theme");
    const bool dark = theme.isEmpty() ? app.styleHints()->colorScheme() == Qt::ColorScheme::Dark : theme == "dark";
    const auto result = runBuiltinPlugin("file-search", dark, option("--data-dir"));
    if (instance)
        CloseHandle(instance);
    return result;
}
