## the editor's C# API (Other.Editor). it is the editor's own: the editor loads it when it
##  starts and a packaged game has no copy. the editor's windows (OtherEditorCs) and, later,
##  a project's own editor windows are written against it
include(CSharpUtilities)
add_library(OtherEditor SHARED)
set_target_properties(OtherEditor PROPERTIES
  DOTNET_SDK "Microsoft.NET.Sdk"
  DOTNET_TARGET_FRAMEWORK "net9.0"
  VS_GLOBAL_AllowUnsafeBlocks "true"
  VS_GLOBAL_Nullable "enable"
)

target_sources(OtherEditor PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/selection.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/edits.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-view.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/playback.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/playback-bar.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-viewport.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/canvas-view.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui-objects.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-tools.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/handles.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/project-scenes.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-graph.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/project-scripts.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/load-recovery.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/compile.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/dialogs.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/projects.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/commands.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/editor-commands.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-editors.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-creators.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-actions.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/thumbnails.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/shell.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/editor-state.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/material-edit.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/animation-graph-edit.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/surface-graph-edit.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/prefabs.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/type-names.cs
)
target_link_libraries(OtherEditor PUBLIC OtherCs OtherCsBindings)
