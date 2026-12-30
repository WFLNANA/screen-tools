#pragma once
#include "monitorlayout.h"
#include <functional>

class QWidget;

namespace Monitor
{
enum EditorPage
{
    MetricsPage,
    StylesPage,
    PalettePage,
    AppearancePage,
    HardwarePage
};
bool editOptions(QWidget *owner, const View &view, Layout &layout, Profiles &profiles, bool &show, int page,
                 std::function<void(bool)> preview, std::function<void()> &geometryChanged);
} // namespace Monitor
