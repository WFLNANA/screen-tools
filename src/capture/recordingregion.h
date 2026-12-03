#pragma once

#include "recording/recordhud.h"
#include <optional>

struct DesktopFrame;
struct PreparedRecordingRegion
{
    QRect area;
    RecordingOptions options;
};
std::optional<PreparedRecordingRegion> prepareRecordingRegion(const DesktopFrame &frame, RecordHud &hud,
                                                             bool speaker, bool microphone, const QString &resolution);
