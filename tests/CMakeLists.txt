if (NOT TARGET gtest)
  add_subdirectory(gtest)
endif()

enable_testing()

add_executable(other_tests)
target_compile_definitions(other_tests PRIVATE OTHER_TEST_ENVIRONMENT)
target_sources(other_tests
    PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/fuzzing.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/version_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/transform_matrix_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/config_table_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/reflection_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/state_machine_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/job_system_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/filesystem_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/event_system_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/logger_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/path_helpers_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/asset_path_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/settled_changes_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/exe_adjacent_config_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/frame_statistics_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/engine_stats_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/bounding_box_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/frustum_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/core/euler_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/cli/cli_tool_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/cli/process_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/cli/scene_tool_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/cli/vm_tool_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/arena/arena_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/arena/arena_buffer_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/arena/scope_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/data-structures/memory_pool_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/data-structures/graph_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/data-structures/spsc_buffer_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/ref/ref_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ref/weak_ref_tests.cpp
    
    ${CMAKE_CURRENT_SOURCE_DIR}/value/value_test.cpp
    
    ${CMAKE_CURRENT_SOURCE_DIR}/serialization/serialization_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/serialization/scene_document_tests.cpp
    
    ${CMAKE_CURRENT_SOURCE_DIR}/thread/thread_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/message/message_bus_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/message/message_serialization_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_environment_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/callback_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/action_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/lua_script_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/project_lua_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/lua_environment_info_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/lua_device_bindings_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/main_thread_only_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_boundary_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_project_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/behavior_lifecycle_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/behavior_fields_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/scene_object_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_maths_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_time_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_input_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_object_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_asset_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_physics_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_audio_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_view_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_storage_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_event_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_maths_api_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_draw_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_wait_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/script_api_list_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/lua_behavior_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/transition_callback_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/click_callback_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/component_description_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/component_fields_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scripting/type_choice_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/scene/scene_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/scene_graph_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/scene_serializer_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/scene_lighting_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/object_tags_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/prefab_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/game_ui_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/asset_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/asset_hold_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/project_tool_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/scene_time_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/object_transforms_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/scene/object_active_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/physics/simulation_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/shape_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/contact_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/character_controller_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/debug_and_lifecycle_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/box3d_backend_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/query_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/jolt_profiler_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/physics/step_beside_frame_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/audio/audio_environment_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/audio_import_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/audio/audio_scene_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/gpu_buffer_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/view_culling_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/camera_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/reflection_probe_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/probe_grid_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/post_effects_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/detail_level_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/shadow_cascade_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/light_shadow_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/light_list_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/frame_binding_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/model_importer_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/texture_importer_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/animation_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/animation_graph_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/material_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/surface_shader_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/shader_source_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/shader_file_watch_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/pipeline_declarations_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/material_declarations_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/animation_graph_declarations_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/input/input_map_declarations_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/renderer/text_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/assets/glob_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/asset_resolver_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/asset_database_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/file_watcher_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/network/network_thread_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/network/slot_registry_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/network/acknowledgement_list_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/network_thread_test_runner.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/vm/lexer_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/simple_parsing_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/simple_compiling_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/simple_linking_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/oasm_parsing_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/oasm_parsing2_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/ocmd_compiler_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/ocmd_linker_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/obin_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_lexer_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_parser_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_lowering_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_kinds_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_reach_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_declaration_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/asset_block_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/asset_footprint_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/callable_blocks_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/command_pipeline_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/project_program_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/vm_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vm/vm_number_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/ui/console_log_layout_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/window_registry_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/menu_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/script_window_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/behaviors_widget_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/ui_enum_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/theme_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/node_editor_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/node_layout_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/environment_console_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/project/script_assembly_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/pipeline_collector_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/project_compiler_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/project_file_changes_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/project_paths_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/scene_recovery_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/scene_transitions_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/project/script_type_choices_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/editor/editor_services_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/editor_camera_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/scene_pick_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/scene_handles_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/scene_graph_edits_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/scene_graph_service_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/thumbnail_cache_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/material_editor_service_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/animation_graph_editor_service_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/surface_graph_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/asset_picture_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/prefab_edits_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/editor_scripts_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/editor/new_asset_files_tests.cpp

    ${CMAKE_CURRENT_SOURCE_DIR}/scratch_tests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/other_test_main.cpp
)
target_include_directories(other_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(other_tests PUBLIC otherlib other_editor_services gmock)
## what other_test.hpp includes; most suites start from it, and it has no include
##  guard, so it cannot be precompiled itself
target_precompile_headers(other_tests PRIVATE
  <gtest/gtest.h>
  [["physics/physics_environment.hpp"]]
  [["script/scripting_environment.hpp"]]
  [["other.hpp"]]
)

# TODO: fix - runs at build time, before DLLs are copied, so it can't find tests and breaks the pipeline
# include(GoogleTest)
# gtest_discover_tests(other_tests)

add_subdirectory(harness)