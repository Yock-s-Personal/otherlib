enable_language(CSharp)
include(CSharpUtilities)

add_library(OtherCs SHARED)
set_target_properties(OtherCs PROPERTIES
  DOTNET_SDK "Microsoft.NET.Sdk"
  DOTNET_TARGET_FRAMEWORK "net9.0"
  VS_GLOBAL_AllowUnsafeBlocks "true"
  VS_GLOBAL_Nullable "enable"
)

target_sources(OtherCs PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/fnv.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/exceptions.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/serializable-field.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/callback_binding_attribute.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/callbacks.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/assets.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/debug.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/other-object.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/other-behavior.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/behavior-host.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/behavior-fields.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/asset-ref.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/asset-create-menu-attribute.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/asset-action-menu-attribute.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/asset-hold.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/filesystem.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/mathf.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/int_vec2.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/int_vec3.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/int_vec4.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/vec2.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/vec3.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/vec4.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/quaternion.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/matrix.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/ray.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/plane.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/bounds.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/color.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/random.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/script-values.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/events.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/input.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/animation-clip.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/audio.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/audio-clip.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/time.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/timers.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/driver.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/storage.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/file-encoders.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/project.cs

  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/raw-vertex.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/vertex.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/raw-index.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/index.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/texture.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/mesh.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/renderer.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/screen.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/draw.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/ui.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/inspector.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/ui-window.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/window-host.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/editor-window-attribute.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/ui-enums.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/windows.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/widgets.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/menus.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/draw-list.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/node-canvas.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/item-probe.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/textures.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/theme.cs

  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/other-abi.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/native-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/native-field.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/component-type.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/behavior-names.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/field-stream.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/engine-stats.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/core/frame-stats.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/widgets-inspector.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/widgets-behaviors.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/UI/widgets-components.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/transform.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/render-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/material.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/grid-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/character-controller.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/object-tags.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/camera-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/camera.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/light-components.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/sky-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/reflection-probe-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/probe-grid-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/post-effects-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/post-volume-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/fog-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/animation-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/joint-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/physics-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/physics.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/audio-source-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/audio-listener-component.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/scene-behavior.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/scene-object.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/scene.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/scenes.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/game-ui.cs
  ${CMAKE_CURRENT_SOURCE_DIR}/src/scene/ui-components.cs


  ${CMAKE_CURRENT_SOURCE_DIR}/src/util/log.cs
)
target_link_libraries(OtherCs PUBLIC OtherCsBindings)