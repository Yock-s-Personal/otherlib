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
)
target_link_libraries(DotnetTesting PRIVATE OtherCs OtherEditor)