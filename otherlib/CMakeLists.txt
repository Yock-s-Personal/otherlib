set(OCMD_FILE_FORMAT_VERSION_MAJOR "0")
set(OCMD_FILE_FORMAT_VERSION_MINOR "2")
set(OCMD_FILE_FORMAT_VERSION_PATCH "0")
configure_version_header(
  "ocmd_file_format_version.hpp"
  "OTHERLIB_VM_COMMAND_FILES_OCMD_FILE_FORMAT"
  "OCMD_FILE_FORMAT"
  "${OCMD_FILE_FORMAT_VERSION_MAJOR}"
  "${OCMD_FILE_FORMAT_VERSION_MINOR}"
  "${OCMD_FILE_FORMAT_VERSION_PATCH}"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/vm/ocmd_file_format_version.hpp"
)


add_library(otherlib)
target_sources(otherlib 
  PRIVATE 
    src/plugin/library_handle.cpp
    src/plugin/plugin.cpp
    src/plugin/plugin_enter.cpp
      
    src/driver/driver_system.cpp
    src/driver/systems/network_system.cpp
    src/driver/systems/job_driver_system.cpp
    src/driver/systems/event_driver_system.cpp
    src/driver/systems/input_driver_system.cpp
    src/driver/systems/asset_system.cpp
    src/driver/systems/system_bin.cpp
    src/ui/item_probe.cpp
    src/driver/systems/audio_system.cpp
    src/driver/systems/scripting_system.cpp
    src/driver/systems/rendering_system.cpp
    src/driver/systems/vm_system.cpp
    src/driver/systems/scene_system.cpp
    src/driver/systems/project_system.cpp
    src/driver/systems/driver_plugin.cpp
    src/driver/environment_registry.cpp
    src/driver/driver_kernel.cpp
    src/driver/subsystem_registry.cpp
    src/driver/driver.cpp
    src/driver/frame_statistics.cpp

    src/input/input_map_declarations.cpp

    # src/object/...

    src/project/project.cpp
    src/project/project_lua.cpp
    src/project/scene_transitions.cpp
    src/project/script_type_choices.cpp
    src/project/script_assembly.cpp
    src/project/pipeline_collector.cpp
    src/project/project_compiler.cpp
    src/project/project_file_changes.cpp
    src/project/compile_session.cpp

    src/render/default_pass_executor_resolver.cpp

    src/scripting/bindings.cpp
    src/scripting/lua_environment_info.cpp
    src/scripting/lua_device_bindings.cpp
    src/scripting/lua_behaviors.cpp
    src/project/behavior_names.cpp
    src/scripting/lua_event_listeners.cpp
    src/scripting/scene_interface.cpp
    src/scripting/binding_descriptor.cpp
    src/scripting/component_fields.cpp
    src/scripting/component_reach.cpp
    src/scripting/enum_description.cpp
    src/scripting/game_time.cpp
    src/scripting/game_input.cpp
    src/scripting/lua_bindings/bind_glm_vectors.cpp
    src/scripting/lua_bindings/bind_glm_matrices.cpp
    src/scripting/lua_bindings/bind_math_types_lua.cpp
    src/scripting/lua_bindings/bind_script_maths_lua.cpp
    src/scripting/lua_bindings/bind_rendering_types_lua.cpp
    src/scripting/dotnet_bindings/environment_api_bindings.cpp
    src/scripting/dotnet_bindings/core_bindings.cpp
    src/scripting/dotnet_bindings/ui_bindings.cpp
    src/scripting/dotnet_bindings/ui_draw_list_bindings.cpp
    src/scripting/dotnet_bindings/ui_node_canvas_bindings.cpp
    src/scripting/dotnet_bindings/asset_database_bindings.cpp
    src/scripting/dotnet_bindings/asset_hold_bindings.cpp
    src/scripting/dotnet_bindings/physics_bindings.cpp
    src/scripting/dotnet_bindings/audio_bindings.cpp
    src/scripting/dotnet_bindings/game_view_bindings.cpp
    src/scripting/dotnet_bindings/storage_bindings.cpp
    src/scripting/dotnet_bindings/material_bindings.cpp
    src/scripting/dotnet_bindings/texture_bindings.cpp
    src/scripting/dotnet_bindings/driver_bindings.cpp
    src/scripting/dotnet_bindings/scene_bindings.cpp
    src/scripting/dotnet_bindings/scene_object_bindings.cpp
    src/scripting/dotnet_bindings/component_bindings.cpp
    src/scripting/dotnet_bindings/behavior_bindings.cpp
    src/scripting/dotnet_bindings/draw_bindings.cpp
    src/scripting/dotnet_bindings/event_bindings.cpp
    src/scripting/dotnet_bindings/input_bindings.cpp
    src/scripting/dotnet_bindings/project_bindings.cpp
    src/scripting/dotnet_bindings/window_bindings.cpp
    src/scripting/dotnet_bindings/inspector_bindings.cpp
    src/scripting/interfaces/networking_interfaces.cpp
    src/scripting/interfaces/rendering_interfaces.cpp
    src/scripting/interface_registry.cpp
    src/scripting/main_thread_only.cpp
    src/scripting/other_abi.cpp
    src/scripting/script_assets.cpp
    src/scripting/script_audio.cpp
    src/scripting/script_camera.cpp
    src/scripting/script_draw.cpp
    src/scripting/script_messages.cpp
    src/scripting/script_random.cpp
    src/scripting/script_storage.cpp
    src/scripting/script_values.cpp
    src/scripting/script_waits.cpp
    src/scripting/script_window.cpp
    src/scripting/script_physics.cpp
    src/scripting/script_pictures.cpp
    src/scripting/script_pipelines.cpp

    src/scripting/actions/action.cpp
    src/scripting/actions/callback.cpp

    src/scripting/execution_nodes/source_sink_nodes.cpp
    src/scripting/execution_nodes/arithmetic_nodes.cpp
    src/scripting/execution_nodes/linear_algebra_nodes.cpp
    src/scripting/execution_nodes/transform_nodes.cpp
    src/scripting/execution_node.cpp
    src/scripting/execution_graph.cpp
    src/scripting/environment_interface.cpp

    src/vm/diagnostics/vm_diagnostic.cpp
    src/vm/diagnostics/diagnostic_sink.cpp
    src/vm/diagnostics/ocmd_trace_sink.cpp
    src/vm/diagnostics/lexer_error_sink.cpp
    src/vm/diagnostics/oasm_error_sink.cpp
    src/vm/diagnostics/source_map.cpp
    src/vm/diagnostics/diagnostic_engine.cpp
    src/vm/command_files/token.cpp
    src/vm/command_files/lexer.cpp
    src/vm/command_files/code_block.cpp
    src/vm/command_files/data_block.cpp
    src/vm/command_files/oasm_parser.cpp
    src/vm/command_files/opcode_builder.cpp
    src/vm/command_files/code_generator.cpp
    src/vm/command_files/ocmd_compiler.cpp
    src/vm/command_files/ocmd_linker.cpp
    src/vm/command_files/ocmd_toolchain.cpp
    src/vm/command_files/ocmd_debug_info.cpp
    src/vm/command_language/command_lexer.cpp
    src/vm/command_language/command_parser.cpp
    src/vm/command_language/command_lowering.cpp
    src/vm/command_language/command_declarations.cpp
    src/vm/command_language/command_assets.cpp
    src/vm/command_files/asset_block.cpp
    src/vm/command_files/asset_footprint.cpp
    src/vm/command_files/callable_blocks.cpp
    src/render/pipeline_declarations.cpp
    src/render/material_declarations.cpp
    src/render/animation_graph_declarations.cpp
    src/vm/devices/core_command_device.cpp
    src/vm/devices/event_device.cpp
    src/vm/devices/asset_device.cpp
    src/vm/devices/scene_device.cpp
    src/vm/devices/project_device.cpp
    src/vm/devices/component_device.cpp
    src/vm/devices/time_device.cpp
    src/vm/devices/timer_device.cpp
    src/vm/devices/input_device.cpp
    src/vm/devices/material_device.cpp
    src/vm/devices/object_device.cpp
    src/vm/devices/transform_device.cpp
    src/vm/devices/physics_device.cpp
    src/vm/devices/audio_device.cpp
    src/vm/devices/camera_device.cpp
    src/vm/devices/draw_device.cpp
    src/vm/devices/storage_device.cpp
    src/vm/devices/math_device.cpp
    src/vm/vm_error.cpp
    src/vm/device_utils.cpp
    src/vm/code_generator_000.cpp
    src/vm/default_symbol_resolver.cpp
    src/vm/instruction.cpp
    src/vm/opcode.cpp
    src/vm/command_bus.cpp
    src/vm/command_device.cpp
    src/vm/builtin_command_devices.cpp
    src/vm/control_table.cpp
    src/vm/vm_type.cpp
    src/vm/other_device.cpp
    src/vm/decompiler.cpp
    src/vm/hooks.cpp
    src/vm/project_program.cpp
    src/vm/callable_program.cpp
    src/vm/vm.cpp

    src/tools/environment_console.cpp
    src/tools/scene_cli_tool.cpp
    src/tools/model_cli_tool.cpp
    src/tools/material_cli_tool.cpp
    src/tools/vm_cli_tool.cpp
    src/tools/compile_cli_tool.cpp

    src/ui/type-bindings/value_ui.cpp
    src/ui/type-bindings/vm_ui.cpp
    src/ui/type-bindings/scene_ui.cpp
    src/ui/console/console_widgets.cpp
    src/ui/console/console_input_node.cpp
    src/ui/console/console_history_node.cpp
    src/ui/console/console_log_layout.cpp
    src/ui/console/console_log_pane.cpp
    src/ui/console/console.cpp
    src/ui/menu-bar/menu_item.cpp
    src/ui/menu-bar/menu.cpp
    src/ui/menu-bar/menu_bar.cpp
    src/ui/asset_picker.cpp
    src/ui/field_editor_registry.cpp
    src/ui/folder_dialog.cpp
    src/ui/inspector_widgets.cpp
    src/ui/ui_widgets.cpp
    src/ui/type_database.cpp
    src/ui/window_registry.cpp
    src/ui/script_window.cpp
    src/ui/script_draw_guard.cpp
    src/ui/driver_ui.cpp

    src/other.cpp
)

if (MSVC)
  target_sources(otherlib
      PRIVATE
        platform/windows/windows_library_handle.cpp
        platform/windows/windows_plugin.cpp
  )
  set(PLATFORM_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/windows")
else()
  set(PLATFORM_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/linux")
endif()

target_include_directories(otherlib 
  PUBLIC 
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${PLATFORM_INCLUDE_DIR}>
    $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(otherlib PRIVATE OTHERLIB_STATIC_LIBRARY)

foreach(extern_dir ${OTHER_EXTERN_INCLUDE_DIRS})
  target_include_directories(otherlib 
    PUBLIC 
      $<BUILD_INTERFACE:${extern_dir}>
      $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}>    
  )
endforeach()

target_link_directories(otherlib PUBLIC 
  $<BUILD_INTERFACE:${OTHER_EXTERN_DIR}/sol2/lib>
)
## other_cli rides along so cli tools stay invocable from inside any running environment
target_link_libraries(otherlib PUBLIC other_scene other_ui other_renderer other_physics other_audio other_scripting other_network other_steam other_core other_cli)

add_library(otherlib_main STATIC src/other_main.cpp)
target_link_libraries(otherlib_main PUBLIC otherlib)
target_include_directories(otherlib_main PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}>
)

add_executable(otherlib_driver)
target_sources(otherlib_driver PRIVATE src/other_main.cpp)
target_compile_definitions(otherlib_driver PRIVATE OTHER_CLIENT)
target_link_libraries(otherlib_driver PUBLIC otherlib)
target_include_directories(otherlib_driver PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:${OTHER_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(otherlib_driver PRIVATE OTHER_CLIENT)

other_install_module(otherlib "")
install(
  TARGETS otherlib_main
  EXPORT otherlib-targets
  LIBRARY DESTINATION "${OTHER_INSTALL_LIBDIR}"
  ARCHIVE DESTINATION "${OTHER_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${OTHER_INSTALL_BINDIR}"
  INCLUDES DESTINATION "${OTHER_INSTALL_INCLUDEDIR}"
)