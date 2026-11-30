add_library(other_ui STATIC)
target_sources(other_ui
  PRIVATE
    src/theme/ui_theme_settings.cpp
    src/theme/font.cpp
    src/theme/theme.cpp
    
    src/ui/unicode.cpp
    src/ui/ui_helpers.cpp
    src/ui/ui_node.cpp
    src/ui/ui_window.cpp
    src/ui/node_editor_math.cpp
    src/ui/node_editor.cpp
    src/ui/node_layout.cpp
)
target_include_directories(other_ui 
  PUBLIC 
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}/ui>
)
target_link_libraries(other_ui PRIVATE imgui other_renderer other_physics other_scripting other_network other_core)

target_precompile_headers(other_ui PRIVATE <imgui/imgui.h>)

other_install_module(other_ui "ui")