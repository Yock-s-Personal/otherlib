include(CSharpUtilities)
add_library(OtherEditorCs SHARED)
set_target_properties(OtherEditorCs PROPERTIES
  DOTNET_SDK "Microsoft.NET.Sdk"
  DOTNET_TARGET_FRAMEWORK "net9.0"
  VS_GLOBAL_AllowUnsafeBlocks "true"
  VS_GLOBAL_Nullable "enable"
)

target_sources(OtherEditorCs PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/project-overview-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-hierarchy-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-list-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/behavior-names-prompt.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/type-names-prompt.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/type-names-list.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-graph-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-browser-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-browser-dialogs.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-openers.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/engine-asset-creators.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/engine-asset-actions.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/material-editor-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/animation-graph-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/surface-graph-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/object-editor-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/project-compiler-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/project-creator-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/profiler-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/select-tool.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui-rect-tool.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui-inspector.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/transform-tools.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene-toolbar.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/view-axes-tool.cs
)
target_link_libraries(OtherEditorCs PUBLIC OtherEditor OtherCs OtherCsBindings)