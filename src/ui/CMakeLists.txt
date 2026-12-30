add_library(desk_ui STATIC panelstyle.cpp glass.cpp actionscene.cpp motion.cpp timepicker.cpp notification.cpp)
target_include_directories(desk_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(desk_ui PUBLIC Qt6::Widgets PRIVATE user32)
