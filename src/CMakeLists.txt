add_subdirectory(ui)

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
    capture/longshot.cpp
    capture/scrollstitch.cpp
)
target_link_libraries(desk_capture
    PUBLIC Qt6::Widgets
    PRIVATE desk_recording desk_ui dwmapi gdi32 ole32 user32 windowscodecs
)

add_library(desk_display STATIC display/eyes.cpp)
target_link_libraries(desk_display PUBLIC Qt6::Core PRIVATE advapi32 gdi32 user32)

add_library(desk_network STATIC network/networkpage.cpp)
target_link_libraries(desk_network PUBLIC Qt6::Widgets PRIVATE desk_ui iphlpapi ws2_32 user32)
qt_add_resources(desk_network "network_scripts"
    PREFIX "/network"
    BASE "network"
    FILES network/networkprobe.ps1 network/networkchange.ps1
)

add_library(desk_builtin_plugins STATIC plugins/builtinplugins.cpp)
target_link_libraries(desk_builtin_plugins PUBLIC Qt6::Widgets PRIVATE desk_ui user32)

add_library(desk_plugins STATIC plugins/releasepage.cpp plugins/screenshotocr.cpp)
target_link_libraries(desk_plugins PUBLIC Qt6::Widgets PRIVATE desk_builtin_plugins desk_ui user32)

add_library(desk_settings STATIC settings/settingspage.cpp)
target_link_libraries(desk_settings PUBLIC Qt6::Widgets PRIVATE desk_ui advapi32 user32)

add_library(desk_system STATIC
    system/systemcharts.cpp
    system/systeminfopage.cpp
    system/systemsampler.cpp
    system/taskbarmetrics.cpp
)
target_link_libraries(desk_system
    PUBLIC Qt6::Widgets
    PRIVATE desk_ui pdh iphlpapi ole32 oleaut32 uiautomationcore uuid user32 gdi32
)
