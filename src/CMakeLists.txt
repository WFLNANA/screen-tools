add_subdirectory(ui)

add_library(desk_memo STATIC memo/memoaccess.cpp memo/memovault.cpp memo/memowindows.cpp memo/memopage.cpp)
target_compile_features(desk_memo PRIVATE cxx_std_20)
target_link_libraries(desk_memo PUBLIC Qt6::Widgets PRIVATE desk_ui bcrypt crypt32 credui secur32 advapi32 ole32 runtimeobject user32)

add_library(desk_recording STATIC
    recording/audio.cpp
    recording/recorder.cpp
    recording/recordhud.cpp
    recording/worker.cpp
)
target_link_libraries(desk_recording
    PUBLIC Qt6::Widgets
    PRIVATE desk_ui dwmapi ole32 uuid ksuser user32
)

add_library(desk_capture STATIC
    capture/capture.cpp
    capture/displayselection.cpp
    capture/longshot.cpp
    capture/screenshotocr.cpp
    capture/scrollstitch.cpp
    capture/selectionoverlay.cpp
    capture/timedscreenshot.cpp
)
target_link_libraries(desk_capture
    PUBLIC Qt6::Widgets
    PRIVATE desk_recording desk_ui dwmapi gdi32 ole32 user32 windowscodecs
)

add_library(desk_display STATIC display/eyes.cpp)
target_link_libraries(desk_display PUBLIC Qt6::Core PRIVATE advapi32 gdi32 user32)

add_library(desk_settings STATIC settings/settingspage.cpp settings/updates.cpp)
target_link_libraries(desk_settings PUBLIC Qt6::Widgets PRIVATE desk_ui advapi32 user32)

add_library(desk_system STATIC
    system/desktopmetrics.cpp
    system/monitorlayout.cpp
    system/monitorview.cpp
    system/monitoreditor.cpp
    system/systemcharts.cpp
    system/systeminfopage.cpp
    system/systemsampler.cpp
    system/taskbarmetrics.cpp
)
target_link_libraries(desk_system
    PUBLIC Qt6::Widgets
    PRIVATE desk_ui dxgi pdh iphlpapi ole32 oleaut32 uiautomationcore uuid user32 gdi32
)
