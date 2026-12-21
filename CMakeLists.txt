cmake_minimum_required(VERSION 3.20)
set(DESKTOOLS_VERSION "1.0.0" CACHE STRING "ScreenDesk release version")
project(ScreenDesk VERSION ${DESKTOOLS_VERSION} LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
add_compile_options(/utf-8 /EHsc)
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/src")
add_subdirectory(src)

set(DESKTOOLS_PRODUCT_NAME "简助手")
set(DESKTOOLS_EXECUTABLE_NAME "简助手.exe")
configure_file(package/app.rc.in app.rc @ONLY)
set(DESK_PANEL_SOURCES
    src/app/mainwindow.cpp
    src/app/quickpanel.cpp
    src/app/skyline.cpp
    src/app/toolbox.cpp
    src/app/alarm.cpp
)
set(DESK_PANEL_LIBRARIES
    desk_capture desk_display desk_plugins desk_builtin_plugins desk_memo
    desk_recording desk_settings desk_system desk_ui dwmapi user32 wtsapi32
)
qt_add_executable(ScreenDesk WIN32 src/app/main.cpp ${DESK_PANEL_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
target_compile_definitions(ScreenDesk PRIVATE DESKTOOLS_VERSION="${DESKTOOLS_VERSION}")
target_link_libraries(ScreenDesk PRIVATE ${DESK_PANEL_LIBRARIES})
qt_add_resources(desk_ui "theme_artwork" PREFIX "/themes" BASE "package"
    FILES package/qinglan-banner.png package/jigui-banner.png
          package/jianshan-day.png package/jianshan-night.png package/skyline-icons.png)

option(DESK_BUILD_SEARCH_PLUGIN "Build the standalone file search plugin" OFF)
if(DESK_BUILD_SEARCH_PLUGIN)
    set(DESKTOOLS_PRODUCT_NAME "文件快速搜索")
    set(DESKTOOLS_EXECUTABLE_NAME "FileSearch.exe")
    configure_file(package/app.rc.in filesearch.rc @ONLY)
    qt_add_executable(FileSearch WIN32 src/plugins/filesearchmain.cpp "${CMAKE_CURRENT_BINARY_DIR}/filesearch.rc")
    target_link_libraries(FileSearch PRIVATE desk_builtin_plugins desk_ui user32)
endif()

option(DESK_TESTS "Build desktop smoke checks" OFF)
if(DESK_TESTS)
    add_executable(WorkspaceTests tests/workspace.cpp ${DESK_PANEL_SOURCES})
    target_link_libraries(WorkspaceTests PRIVATE ${DESK_PANEL_LIBRARIES})

    add_executable(MemoVaultTests tests/memo_vault.cpp)
    target_link_libraries(MemoVaultTests PRIVATE desk_memo)

    add_executable(MemoUiTests tests/memo_ui.cpp)
    target_link_libraries(MemoUiTests PRIVATE desk_memo desk_ui)

    add_executable(DeskTests tests/smoke.cpp)
    target_link_libraries(DeskTests PRIVATE desk_capture desk_recording dwmapi user32)

    add_executable(CaptureUiTests tests/capture_ui.cpp)
    target_link_libraries(CaptureUiTests PRIVATE desk_capture desk_recording desk_ui dwmapi user32)

    add_executable(SystemInfoTests tests/systeminfo.cpp)
    target_link_libraries(SystemInfoTests PRIVATE desk_system desk_ui iphlpapi)

    add_executable(TaskbarClickTests tests/taskbar_click.cpp)
    target_link_libraries(TaskbarClickTests PRIVATE desk_system user32)

    add_executable(SettingsTests tests/settings.cpp)
    target_link_libraries(SettingsTests PRIVATE desk_settings desk_ui user32 advapi32)

    add_executable(HealthRestartTests tests/health_restart.cpp ${DESK_PANEL_SOURCES})
    target_link_libraries(HealthRestartTests PRIVATE ${DESK_PANEL_LIBRARIES})

    add_executable(UpdateFlowTests tests/update_flow.cpp ${DESK_PANEL_SOURCES})
    target_link_libraries(UpdateFlowTests PRIVATE ${DESK_PANEL_LIBRARIES})

    add_executable(PluginThemeTests tests/plugin_theme.cpp)
    target_link_libraries(PluginThemeTests PRIVATE desk_plugins desk_ui)

    add_executable(DisplayTests tests/display.cpp)
    target_link_libraries(DisplayTests PRIVATE Qt6::Core advapi32)
endif()
