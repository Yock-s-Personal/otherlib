add_library(other_renderer STATIC)
target_sources(other_renderer
    PRIVATE
      src/gpu_resource/renderer_resource.cpp
      src/gpu_resource/shader.cpp
      src/gpu_resource/texture.cpp
      src/gpu_resource/texture_importer.cpp
      src/gpu_resource/cube_map.cpp
      src/gpu_resource/gpu_buffer.cpp
      src/gpu_resource/mesh.cpp
      src/gpu_resource/framebuffer.cpp
      src/gpu_resource/material.cpp
      
      src/model/vertex.cpp
      src/model/skeleton.cpp
      src/model/pose.cpp
      src/model/model_importer.cpp
      src/model/model_source.cpp
      
      ## remove these later
      src/renderer/util/pipeline_asset_validation.cpp
      
      src/renderer/resource_tag.cpp
      src/renderer/material_layout.cpp
      src/renderer/frame_binding_registry.cpp
      src/renderer/render_executor_registry.cpp
      src/renderer/pass_executor_resolver.cpp
      src/renderer/window_manager.cpp
      src/renderer/rendering_api.cpp
      src/renderer/renderer_backend.cpp
      src/renderer/camera.cpp
      src/renderer/pass_context.cpp
      src/renderer/render_pass.cpp
      src/renderer/frame_node.cpp
      src/renderer/render_graph.cpp
      src/renderer/pipeline_definition.cpp
      src/renderer/render_stream_registry.cpp
      src/renderer/render_stream.cpp
      src/renderer/debug_draw.cpp
      src/renderer/render_pipeline.cpp
      src/renderer/renderer.cpp

      src/renderer/backends/opengl_api.cpp
      src/renderer/backends/gl_profiler_backend.cpp

      src/text/font.cpp
      src/text/font_maker.cpp
      src/text/font_source.cpp
      src/text/text_layout.cpp
)

target_include_directories(other_renderer 
  PUBLIC 
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}/renderer>
)
target_link_directories(other_renderer PUBLIC 
  $<BUILD_INTERFACE:${OTHER_LIBRARIES_PATH}>
  $<INSTALL_INTERFACE:${OTHER_INSTALL_LIBDIR}>
)
target_link_libraries(other_renderer PRIVATE imgui SDL3 glad ${ASSIMP_NAME} other_core msdf-atlas-gen freetype)

## msdfgen and msdf-atlas-gen, which make a font's glyphs from what FreeType reads of it.
##  private: text/font_maker.cpp is the one file that includes them, and FreeType has no
##  headers here at all
target_include_directories(other_renderer PRIVATE
  ${OTHER_EXTERN_DIR}/msdf-atlas-gen
  ${OTHER_EXTERN_DIR}/msdf-atlas-gen/msdfgen
)

## gpu timestamp zones (gl_profiler.hpp) talk to the host image's tracy client directly;
##  renderer objects must never be pulled into an unloadable plugin image (the client's
##  DLL-unload deadlock - see core/profiler_backend.hpp). flags mirror other_core's.
target_include_directories(other_renderer PRIVATE $<$<OR:$<CONFIG:Profile>,$<CONFIG:ProfileD>>:${OTHER_EXTERN_DIR}/tracy>)
target_compile_definitions(other_renderer PRIVATE
  "$<$<OR:$<CONFIG:Profile>,$<CONFIG:ProfileD>>:TRACY_ENABLE>"
  "$<$<OR:$<CONFIG:Profile>,$<CONFIG:ProfileD>>:TRACY_CALLSTACK=10>"
  "$<$<OR:$<CONFIG:Profile>,$<CONFIG:ProfileD>>:TRACY_ON_DEMAND>"
)

## imgui/SDL are in most renderer TUs but deliberately kept out of public headers;
##  precompile them for this target only
target_precompile_headers(other_renderer PRIVATE <imgui/imgui.h> <SDL3/SDL.h>)


other_install_module(other_renderer "renderer")