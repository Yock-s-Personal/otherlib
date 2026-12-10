## the editor's services and their bindings: what an editor window works with that is not
##  the scene itself. apart from the driver so that the test suite can link it, and apart
##  from otherlib so that a packaged game, which links all of otherlib, has none of it
add_library(other_editor_services STATIC)
target_sources(other_editor_services
  PRIVATE
    src/services/edit_stack.cpp
    src/services/editor_camera.cpp
    src/services/editor_services.cpp
    src/services/editor_bindings.cpp
    src/services/editor_project_bindings.cpp
    src/services/editor_recovery_bindings.cpp
    src/services/editor_view_bindings.cpp
    src/services/editor_handles_bindings.cpp
    src/services/outside_commands.cpp
    src/services/outside_asset_creators.cpp
    src/services/editor_scripts.cpp
    src/services/new_asset_files.cpp
    src/services/editor_lua.cpp
    src/services/compile_service.cpp
    src/services/scene_pick.cpp
    src/services/scene_handles.cpp
    src/services/scene_graph_edits.cpp
    src/services/graph_layout.cpp
    src/services/scene_graph_service.cpp
    src/services/editor_graph_bindings.cpp
    src/services/thumbnail_cache.cpp
    src/services/system_shell.cpp
    src/services/editor_asset_bindings.cpp
    src/services/material_editor_service.cpp
    src/services/editor_material_bindings.cpp
    src/services/animation_graph_editor_service.cpp
    src/services/editor_animation_graph_bindings.cpp
    src/services/surface_graph.cpp
    src/services/surface_graph_editor_service.cpp
    src/services/editor_surface_graph_bindings.cpp
    src/services/prefab_edits.cpp
    src/services/editor_prefab_bindings.cpp
    src/services/editor_type_name_bindings.cpp
    src/services/asset_picture.cpp
)
target_include_directories(other_editor_services
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}/editor>
)
target_link_libraries(other_editor_services PUBLIC otherlib)

add_static_driver(other_editor
  src/ui/render-pipeline-ui/render_pipeline_widgets.cpp
  src/ui/render-pipeline-ui/render_pipeline_viewer.cpp
  src/ui/render-pipeline-ui/render_pipeline_editor.cpp
  src/ui/viewport/viewport.cpp

  src/editor_context.cpp
  src/material_preview.cpp
  src/animation_graph_preview.cpp
  src/asset_picture_drawer.cpp
  src/editor_driver.cpp
)
target_include_directories(other_editor 
  PUBLIC 
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}/editor>
)

target_link_libraries(other_editor PUBLIC other_editor_services)

add_subdirectory(api)
add_subdirectory(dotnet)

install(TARGETS other_editor RUNTIME DESTINATION "${OTHER_INSTALL_BINDIR}/${OTHER_LIB_FAMILY}")
install(
  DIRECTORY "${CMAKE_BINARY_DIR}/other-editor/dotnet/${ASSEMBLY_CONFIG}/"
  DESTINATION "${OTHER_INSTALL_ASSEMBLIES}"
  FILES_MATCHING PATTERN "OtherEditorCs.*"
)
install(
  DIRECTORY "${CMAKE_BINARY_DIR}/other-editor/api/${ASSEMBLY_CONFIG}/"
  DESTINATION "${OTHER_INSTALL_ASSEMBLIES}"
  FILES_MATCHING PATTERN "OtherEditor.*"
)