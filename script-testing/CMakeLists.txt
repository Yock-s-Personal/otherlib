enable_language(CSharp)
include(CSharpUtilities)

add_library(DotnetTesting SHARED)
set_target_properties(DotnetTesting PROPERTIES
  DOTNET_SDK "Microsoft.NET.Sdk"
  DOTNET_TARGET_FRAMEWORK "net9.0"
  VS_GLOBAL_AllowUnsafeBlocks "true"
)

target_sources(DotnetTesting PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/test-object.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/boundary-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/window-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/project-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui-enum-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/theme-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/behavior-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/fields-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/object-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/editor-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/inspector-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/maths-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/click-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ui-edit-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/transition-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/time-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/input-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/object-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/texture-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/render-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/asset-write-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/physics-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/audio-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/view-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/storage-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/event-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/maths-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/draw-api-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/wait-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/behavior-names-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/api-list-probe.cs
)
target_link_libraries(DotnetTesting PRIVATE OtherCs OtherEditor)