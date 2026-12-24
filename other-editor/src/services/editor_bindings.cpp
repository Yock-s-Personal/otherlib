/**
 * \file services/editor_bindings.cpp
 **/
#include "services/editor_bindings.hpp"

#include <iterator>
#include <string_view>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "dotnet/dotnet_host.hpp"

#include "scripting/dotnet_bindings/project_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"

#include "services/editor_services.hpp"
#include "services/new_asset_files.hpp"

namespace other {
  namespace bindings {
    namespace {

      editor_services* editor = nullptr;
      /// code of OtherEditor.dll: set by it, and taken back by it before it is unloaded
      void (*frame_function)() = nullptr;
      void (*scene_view_function)() = nullptr;
      /// kept here as well as in the services: the list can be there before the services are
      outside_commands::add_function command_add = nullptr;
      outside_commands::remove_function command_remove = nullptr;
      outside_commands::run_function command_run = nullptr;
      outside_commands::list_function command_list = nullptr;

      template <auto Fn>
      void bind(dotnet_host& host, const std::string_view name, size_t& refused) {
        if (bind_to_script<Fn>(host, name) != binding_result::BOUND) {
          ++refused;
        }
      }

    }  // namespace

    void set_editor_services(editor_services* services) {
      editor = services;
      if (editor != nullptr) {
        editor->commands.set_list(command_add, command_remove, command_run, command_list);
      }
    }

    editor_services* get_editor_services() {
      return editor;
    }

    size_t bind_editor_functions(dotnet_host& host) {
      PROFILE_SECTION("bindings::bind_editor_functions");
      host.rediscover_binding_points();
      /// an assembly that was just loaded has given no function yet
      frame_function = nullptr;
      scene_view_function = nullptr;
      native_editor_set_command_functions(nullptr, nullptr, nullptr, nullptr);

      size_t refused = 0;
      /// Selection.
      bind<native_editor_selection_revision>(host, "EditorSelectionRevision", refused);
      bind<native_editor_selection_active>(host, "EditorSelectionActive", refused);
      bind<native_editor_selection_get>(host, "EditorSelectionGet", refused);
      bind<native_editor_selection_set>(host, "EditorSelectionSet", refused);
      bind<native_editor_selection_add>(host, "EditorSelectionAdd", refused);
      bind<native_editor_selection_remove>(host, "EditorSelectionRemove", refused);
      bind<native_editor_selection_clear>(host, "EditorSelectionClear", refused);
      /// Edits.
      bind<native_editor_edits_changed>(host, "EditorEditsChanged", refused);
      bind<native_editor_edits_begin>(host, "EditorEditsBegin", refused);
      bind<native_editor_edits_end>(host, "EditorEditsEnd", refused);
      bind<native_editor_edits_drop>(host, "EditorEditsDrop", refused);
      bind<native_editor_edits_can_undo>(host, "EditorEditsCanUndo", refused);
      bind<native_editor_edits_can_redo>(host, "EditorEditsCanRedo", refused);
      bind<native_editor_edits_undo>(host, "EditorEditsUndo", refused);
      bind<native_editor_edits_redo>(host, "EditorEditsRedo", refused);
      bind<native_editor_edits_undo_name>(host, "EditorEditsUndoName", refused);
      bind<native_editor_edits_has_unsaved>(host, "EditorEditsHasUnsaved", refused);
      /// Playback, EditorScene.
      bind<native_editor_playback_state>(host, "EditorPlaybackState", refused);
      bind<native_editor_playback_command>(host, "EditorPlaybackCommand", refused);
      bind<native_editor_scene_save>(host, "EditorSceneSave", refused);
      bind<native_editor_scene_save_copy>(host, "EditorSceneSaveCopy", refused);
      /// SceneViewport.
      bind<native_editor_view_camera>(host, "EditorViewCamera", refused);
      bind<native_editor_view_focus_selection>(host, "EditorViewFocusSelection", refused);
      bind<native_editor_view_orbit>(host, "EditorViewOrbit", refused);
      bind<native_editor_view_look_along>(host, "EditorViewLookAlong", refused);
      bind<native_editor_view_state>(host, "EditorViewState", refused);
      /// GameView. and CanvasView.
      bind<native_editor_ui_element_rect>(host, "EditorUIElementRect", refused);
      bind<native_editor_ui_canvas_frame>(host, "EditorUICanvasFrame", refused);
      bind<native_editor_view_ray>(host, "EditorViewRay", refused);
      bind<native_editor_view_place>(host, "EditorViewPlace", refused);
      bind<native_editor_view_pixel_size>(host, "EditorViewPixelSize", refused);
      bind<native_editor_view_pick>(host, "EditorViewPick", refused);
      bind<native_editor_view_grid>(host, "EditorViewGrid", refused);
      bind<native_editor_view_place_model>(host, "EditorViewPlaceModel", refused);
      /// Handles.
      bind<native_editor_handles_state>(host, "EditorHandlesState", refused);
      bind<native_editor_handles_snaps>(host, "EditorHandlesSnaps", refused);
      bind<native_editor_handles_slide_axis>(host, "EditorHandlesSlideAxis", refused);
      bind<native_editor_handles_slide_plane>(host, "EditorHandlesSlidePlane", refused);
      bind<native_editor_handles_rect>(host, "EditorHandlesRect", refused);
      bind<native_editor_handles_turn>(host, "EditorHandlesTurn", refused);
      bind<native_editor_handles_grab_direction>(host, "EditorHandlesGrabDirection", refused);
      bind<native_editor_handles_stretch_axis>(host, "EditorHandlesStretchAxis", refused);
      bind<native_editor_handles_stretch_all>(host, "EditorHandlesStretchAll", refused);
      bind<native_editor_handles_line>(host, "EditorHandlesLine", refused);
      bind<native_editor_handles_arrow>(host, "EditorHandlesArrow", refused);
      bind<native_editor_handles_circle>(host, "EditorHandlesCircle", refused);
      bind<native_editor_handles_arc>(host, "EditorHandlesArc", refused);
      bind<native_editor_handles_pie>(host, "EditorHandlesPie", refused);
      bind<native_editor_handles_quad>(host, "EditorHandlesQuad", refused);
      bind<native_editor_handles_dot>(host, "EditorHandlesDot", refused);
      bind<native_editor_handles_label>(host, "EditorHandlesLabel", refused);
      /// SceneTools.
      bind<native_editor_set_scene_view_function>(host, "EditorSetSceneViewFunction", refused);
      /// ProjectScenes.
      bind<native_editor_scenes_read>(host, "EditorScenesRead", refused);
      bind<native_editor_scenes_at>(host, "EditorScenesAt", refused);
      bind<native_editor_scenes_scene_name>(host, "EditorScenesSceneName", refused);
      bind<native_editor_scenes_activate>(host, "EditorScenesActivate", refused);
      bind<native_editor_scenes_opening>(host, "EditorScenesOpening", refused);
      /// Commands.
      bind<native_editor_set_frame_function>(host, "EditorSetFrameFunction", refused);
      bind<native_editor_set_command_functions>(host, "EditorSetCommandFunctions", refused);
      bind<native_editor_outside_command_run>(host, "EditorOutsideCommandRun", refused);
      bind<native_editor_outside_command_enabled>(host, "EditorOutsideCommandEnabled", refused);
      bind<native_editor_command_listed>(host, "EditorCommandListed", refused);
      /// AssetCreators.
      bind<native_editor_outside_creators>(host, "EditorOutsideCreators", refused);
      bind<native_editor_outside_creator_at>(host, "EditorOutsideCreatorAt", refused);
      bind<native_editor_outside_creator_make>(host, "EditorOutsideCreatorMake", refused);
      bind<native_editor_new_asset_file>(host, "EditorNewAssetFile", refused);
      /// Compile.
      bind<native_editor_compile_poll>(host, "EditorCompilePoll", refused);
      bind<native_editor_compile_refresh>(host, "EditorCompileRefresh", refused);
      bind<native_editor_compile_count>(host, "EditorCompileCount", refused);
      bind<native_editor_compile_text>(host, "EditorCompileText", refused);
      bind<native_editor_compile_name_problem>(host, "EditorCompileNameProblem", refused);
      bind<native_editor_compile_start>(host, "EditorCompileStart", refused);
      bind<native_editor_compile_progress>(host, "EditorCompileProgress", refused);
      bind<native_editor_compile_stage_label>(host, "EditorCompileStageLabel", refused);
      bind<native_editor_compile_cancel>(host, "EditorCompileCancel", refused);
      bind<native_editor_compile_set_keep>(host, "EditorCompileSetKeep", refused);
      bind<native_editor_compile_result>(host, "EditorCompileResult", refused);
      /// Dialogs, Projects.
      bind<native_editor_pick_folder>(host, "EditorPickFolder", refused);
      bind<native_editor_take_picked_folder>(host, "EditorTakePickedFolder", refused);
      bind<native_editor_pick_file>(host, "EditorPickFile", refused);
      bind<native_editor_take_picked_file>(host, "EditorTakePickedFile", refused);
      bind<native_editor_thumbnail>(host, "EditorThumbnail", refused);
      bind<native_editor_show_in_file_explorer>(host, "EditorShowInFileExplorer", refused);
      bind<native_editor_asset_picture>(host, "EditorAssetPicture", refused);
      bind<native_editor_asset_picture_counts>(host, "EditorAssetPictureCounts", refused);
      bind<native_editor_material_open>(host, "EditorMaterialOpen", refused);
      bind<native_editor_material_close>(host, "EditorMaterialClose", refused);
      bind<native_editor_material_state>(host, "EditorMaterialState", refused);
      bind<native_editor_material_file>(host, "EditorMaterialFile", refused);
      bind<native_editor_material_name>(host, "EditorMaterialName", refused);
      bind<native_editor_material_row_count>(host, "EditorMaterialRowCount", refused);
      bind<native_editor_material_row_at>(host, "EditorMaterialRowAt", refused);
      bind<native_editor_material_slot_count>(host, "EditorMaterialSlotCount", refused);
      bind<native_editor_material_slot_at>(host, "EditorMaterialSlotAt", refused);
      bind<native_editor_material_slot_path>(host, "EditorMaterialSlotPath", refused);
      bind<native_editor_material_set>(host, "EditorMaterialSet", refused);
      bind<native_editor_material_unset>(host, "EditorMaterialUnset", refused);
      bind<native_editor_material_set_texture>(host, "EditorMaterialSetTexture", refused);
      bind<native_editor_material_slot_in_surface>(host, "EditorMaterialSlotInSurface", refused);
      bind<native_editor_material_surface>(host, "EditorMaterialSurface", refused);
      bind<native_editor_material_set_surface>(host, "EditorMaterialSetSurface", refused);
      bind<native_editor_material_step_begin>(host, "EditorMaterialStepBegin", refused);
      bind<native_editor_material_step_end>(host, "EditorMaterialStepEnd", refused);
      bind<native_editor_material_undo>(host, "EditorMaterialUndo", refused);
      bind<native_editor_material_redo>(host, "EditorMaterialRedo", refused);
      bind<native_editor_material_undo_name>(host, "EditorMaterialUndoName", refused);
      bind<native_editor_material_save>(host, "EditorMaterialSave", refused);
      bind<native_editor_material_check_disk>(host, "EditorMaterialCheckDisk", refused);
      bind<native_editor_material_reload>(host, "EditorMaterialReload", refused);
      bind<native_editor_material_keep_copy>(host, "EditorMaterialKeepCopy", refused);
      bind<native_editor_material_create>(host, "EditorMaterialCreate", refused);
      bind<native_editor_material_assign>(host, "EditorMaterialAssign", refused);
      bind<native_editor_material_preview>(host, "EditorMaterialPreview", refused);
      bind<native_editor_material_preview_turn>(host, "EditorMaterialPreviewTurn", refused);
      bind<native_editor_material_preview_draws>(host, "EditorMaterialPreviewDraws", refused);
      /// The animation graph that is being edited.
      bind<native_editor_animation_graph_open>(host, "EditorAnimationGraphOpen", refused);
      bind<native_editor_animation_graph_close>(host, "EditorAnimationGraphClose", refused);
      bind<native_editor_animation_graph_state>(host, "EditorAnimationGraphState", refused);
      bind<native_editor_animation_graph_file>(host, "EditorAnimationGraphFile", refused);
      bind<native_editor_animation_graph_name>(host, "EditorAnimationGraphName", refused);
      bind<native_editor_animation_graph_problems>(host, "EditorAnimationGraphProblems", refused);
      bind<native_editor_animation_graph_save>(host, "EditorAnimationGraphSave", refused);
      bind<native_editor_animation_graph_check_disk>(host, "EditorAnimationGraphCheckDisk", refused);
      bind<native_editor_animation_graph_reload>(host, "EditorAnimationGraphReload", refused);
      bind<native_editor_animation_graph_keep_copy>(host, "EditorAnimationGraphKeepCopy", refused);
      bind<native_editor_animation_graph_create>(host, "EditorAnimationGraphCreate", refused);
      bind<native_editor_animation_graph_undo>(host, "EditorAnimationGraphUndo", refused);
      bind<native_editor_animation_graph_redo>(host, "EditorAnimationGraphRedo", refused);
      bind<native_editor_animation_graph_undo_name>(host, "EditorAnimationGraphUndoName", refused);
      bind<native_editor_animation_graph_step_begin>(host, "EditorAnimationGraphStepBegin", refused);
      bind<native_editor_animation_graph_step_end>(host, "EditorAnimationGraphStepEnd", refused);
      bind<native_editor_animation_graph_parameter_count>(host, "EditorAnimationGraphParameterCount", refused);
      bind<native_editor_animation_graph_parameter_at>(host, "EditorAnimationGraphParameterAt", refused);
      bind<native_editor_animation_graph_state_count>(host, "EditorAnimationGraphStateCount", refused);
      bind<native_editor_animation_graph_state_at>(host, "EditorAnimationGraphStateAt", refused);
      bind<native_editor_animation_graph_state_text>(host, "EditorAnimationGraphStateText", refused);
      bind<native_editor_animation_graph_blend_clip_at>(host, "EditorAnimationGraphBlendClipAt", refused);
      bind<native_editor_animation_graph_transition_count>(host, "EditorAnimationGraphTransitionCount", refused);
      bind<native_editor_animation_graph_transition_at>(host, "EditorAnimationGraphTransitionAt", refused);
      bind<native_editor_animation_graph_condition_at>(host, "EditorAnimationGraphConditionAt", refused);
      bind<native_editor_animation_graph_add_parameter>(host, "EditorAnimationGraphAddParameter", refused);
      bind<native_editor_animation_graph_remove_parameter>(host, "EditorAnimationGraphRemoveParameter", refused);
      bind<native_editor_animation_graph_rename_parameter>(host, "EditorAnimationGraphRenameParameter", refused);
      bind<native_editor_animation_graph_set_parameter>(host, "EditorAnimationGraphSetParameter", refused);
      bind<native_editor_animation_graph_add_state>(host, "EditorAnimationGraphAddState", refused);
      bind<native_editor_animation_graph_remove_state>(host, "EditorAnimationGraphRemoveState", refused);
      bind<native_editor_animation_graph_rename_state>(host, "EditorAnimationGraphRenameState", refused);
      bind<native_editor_animation_graph_set_state>(host, "EditorAnimationGraphSetState", refused);
      bind<native_editor_animation_graph_set_clip>(host, "EditorAnimationGraphSetClip", refused);
      bind<native_editor_animation_graph_set_blend_by>(host, "EditorAnimationGraphSetBlendBy", refused);
      bind<native_editor_animation_graph_add_blend_clip>(host, "EditorAnimationGraphAddBlendClip", refused);
      bind<native_editor_animation_graph_remove_blend_clip>(host, "EditorAnimationGraphRemoveBlendClip", refused);
      bind<native_editor_animation_graph_set_blend_at>(host, "EditorAnimationGraphSetBlendAt", refused);
      bind<native_editor_animation_graph_set_entry>(host, "EditorAnimationGraphSetEntry", refused);
      bind<native_editor_animation_graph_add_transition>(host, "EditorAnimationGraphAddTransition", refused);
      bind<native_editor_animation_graph_remove_transition>(host, "EditorAnimationGraphRemoveTransition", refused);
      bind<native_editor_animation_graph_remove_link>(host, "EditorAnimationGraphRemoveLink", refused);
      bind<native_editor_animation_graph_move_transition>(host, "EditorAnimationGraphMoveTransition", refused);
      bind<native_editor_animation_graph_set_transition>(host, "EditorAnimationGraphSetTransition", refused);
      bind<native_editor_animation_graph_add_condition>(host, "EditorAnimationGraphAddCondition", refused);
      bind<native_editor_animation_graph_remove_condition>(host, "EditorAnimationGraphRemoveCondition", refused);
      bind<native_editor_animation_graph_set_condition>(host, "EditorAnimationGraphSetCondition", refused);
      bind<native_editor_animation_graph_place>(host, "EditorAnimationGraphPlace", refused);
      bind<native_editor_animation_graph_places_begin>(host, "EditorAnimationGraphPlacesBegin", refused);
      bind<native_editor_animation_graph_place_set>(host, "EditorAnimationGraphPlaceSet", refused);
      bind<native_editor_animation_graph_places_end>(host, "EditorAnimationGraphPlacesEnd", refused);
      bind<native_editor_animation_graph_live>(host, "EditorAnimationGraphLive", refused);
      bind<native_editor_animation_graph_live_text>(host, "EditorAnimationGraphLiveText", refused);
      bind<native_editor_animation_graph_live_value>(host, "EditorAnimationGraphLiveValue", refused);
      bind<native_editor_animation_graph_live_set>(host, "EditorAnimationGraphLiveSet", refused);
      bind<native_editor_animation_graph_preview>(host, "EditorAnimationGraphPreview", refused);
      bind<native_editor_animation_graph_preview_turn>(host, "EditorAnimationGraphPreviewTurn", refused);
      bind<native_editor_animation_graph_preview_draws>(host, "EditorAnimationGraphPreviewDraws", refused);
      bind<native_editor_animation_graph_preview_command>(host, "EditorAnimationGraphPreviewCommand", refused);
      bind<native_editor_animation_graph_preview_text>(host, "EditorAnimationGraphPreviewText", refused);
      bind<native_editor_animation_graph_preview_set_model>(host, "EditorAnimationGraphPreviewSetModel", refused);
      /// The surface graph that is being edited.
      bind<native_editor_surface_graph_open>(host, "EditorSurfaceGraphOpen", refused);
      bind<native_editor_surface_graph_close>(host, "EditorSurfaceGraphClose", refused);
      bind<native_editor_surface_graph_state>(host, "EditorSurfaceGraphState", refused);
      bind<native_editor_surface_graph_text>(host, "EditorSurfaceGraphText", refused);
      bind<native_editor_surface_graph_save>(host, "EditorSurfaceGraphSave", refused);
      bind<native_editor_surface_graph_check_disk>(host, "EditorSurfaceGraphCheckDisk", refused);
      bind<native_editor_surface_graph_reload>(host, "EditorSurfaceGraphReload", refused);
      bind<native_editor_surface_graph_keep_copy>(host, "EditorSurfaceGraphKeepCopy", refused);
      bind<native_editor_surface_graph_create>(host, "EditorSurfaceGraphCreate", refused);
      bind<native_editor_surface_graph_undo>(host, "EditorSurfaceGraphUndo", refused);
      bind<native_editor_surface_graph_redo>(host, "EditorSurfaceGraphRedo", refused);
      bind<native_editor_surface_graph_step_begin>(host, "EditorSurfaceGraphStepBegin", refused);
      bind<native_editor_surface_graph_step_end>(host, "EditorSurfaceGraphStepEnd", refused);
      bind<native_editor_surface_graph_kind_count>(host, "EditorSurfaceGraphKindCount", refused);
      bind<native_editor_surface_graph_kind_at>(host, "EditorSurfaceGraphKindAt", refused);
      bind<native_editor_surface_graph_node_count>(host, "EditorSurfaceGraphNodeCount", refused);
      bind<native_editor_surface_graph_node_at>(host, "EditorSurfaceGraphNodeAt", refused);
      bind<native_editor_surface_graph_node_text>(host, "EditorSurfaceGraphNodeText", refused);
      bind<native_editor_surface_graph_input_at>(host, "EditorSurfaceGraphInputAt", refused);
      bind<native_editor_surface_graph_output_at>(host, "EditorSurfaceGraphOutputAt", refused);
      bind<native_editor_surface_graph_add_node>(host, "EditorSurfaceGraphAddNode", refused);
      bind<native_editor_surface_graph_remove_node>(host, "EditorSurfaceGraphRemoveNode", refused);
      bind<native_editor_surface_graph_link>(host, "EditorSurfaceGraphLink", refused);
      bind<native_editor_surface_graph_unlink>(host, "EditorSurfaceGraphUnlink", refused);
      bind<native_editor_surface_graph_set_text>(host, "EditorSurfaceGraphSetText", refused);
      bind<native_editor_surface_graph_set_value>(host, "EditorSurfaceGraphSetValue", refused);
      bind<native_editor_surface_graph_set_size>(host, "EditorSurfaceGraphSetSize", refused);
      bind<native_editor_surface_graph_move>(host, "EditorSurfaceGraphMove", refused);
      bind<native_editor_open_with_system>(host, "EditorOpenWithSystem", refused);
      bind<native_editor_create_project>(host, "EditorCreateProject", refused);
      bind<native_editor_created_project>(host, "EditorCreatedProject", refused);
      bind<native_editor_created_project_opening>(host, "EditorCreatedProjectOpening", refused);
      /// Prefabs.
      bind<native_editor_prefab_state>(host, "EditorPrefabState", refused);
      bind<native_editor_prefab_make>(host, "EditorPrefabMake", refused);
      bind<native_editor_prefab_place>(host, "EditorPrefabPlace", refused);
      bind<native_editor_prefab_put_back>(host, "EditorPrefabPutBack", refused);
      bind<native_editor_prefab_write>(host, "EditorPrefabWrite", refused);
      bind<native_editor_prefab_cut_loose>(host, "EditorPrefabCutLoose", refused);
      bind<native_editor_type_names_stamp>(host, "EditorTypeNamesStamp", refused);
      bind<native_editor_type_names_shared>(host, "EditorTypeNamesShared", refused);
      bind<native_editor_type_names_kept>(host, "EditorTypeNamesKept", refused);
      bind<native_editor_type_names_choose>(host, "EditorTypeNamesChoose", refused);
      /// SceneGraph.
      bind<native_editor_graph_revision>(host, "EditorGraphRevision", refused);
      bind<native_editor_graph_has_project>(host, "EditorGraphHasProject", refused);
      bind<native_editor_graph_scene_count>(host, "EditorGraphSceneCount", refused);
      bind<native_editor_graph_scene_at>(host, "EditorGraphSceneAt", refused);
      bind<native_editor_graph_scene_path>(host, "EditorGraphScenePath", refused);
      bind<native_editor_graph_transition_count>(host, "EditorGraphTransitionCount", refused);
      bind<native_editor_graph_transition_at>(host, "EditorGraphTransitionAt", refused);
      bind<native_editor_graph_function_count>(host, "EditorGraphFunctionCount", refused);
      bind<native_editor_graph_function_at>(host, "EditorGraphFunctionAt", refused);
      bind<native_editor_graph_problem_count>(host, "EditorGraphProblemCount", refused);
      bind<native_editor_graph_problem_at>(host, "EditorGraphProblemAt", refused);
      bind<native_editor_graph_handler_count>(host, "EditorGraphHandlerCount", refused);
      bind<native_editor_graph_handler_at>(host, "EditorGraphHandlerAt", refused);
      bind<native_editor_graph_handler_other>(host, "EditorGraphHandlerOther", refused);
      bind<native_editor_graph_known_function_count>(host, "EditorGraphKnownFunctionCount", refused);
      bind<native_editor_graph_known_function_at>(host, "EditorGraphKnownFunctionAt", refused);
      bind<native_editor_graph_has_function>(host, "EditorGraphHasFunction", refused);
      bind<native_editor_graph_step_begin>(host, "EditorGraphStepBegin", refused);
      bind<native_editor_graph_step_end>(host, "EditorGraphStepEnd", refused);
      bind<native_editor_graph_add_transition>(host, "EditorGraphAddTransition", refused);
      bind<native_editor_graph_remove_transition>(host, "EditorGraphRemoveTransition", refused);
      bind<native_editor_graph_set_when_asked>(host, "EditorGraphSetWhenAsked", refused);
      bind<native_editor_graph_set_starting>(host, "EditorGraphSetStarting", refused);
      bind<native_editor_graph_rename_scene>(host, "EditorGraphRenameScene", refused);
      bind<native_editor_graph_add_scene>(host, "EditorGraphAddScene", refused);
      bind<native_editor_graph_add_new_scene>(host, "EditorGraphAddNewScene", refused);
      bind<native_editor_graph_remove_scene>(host, "EditorGraphRemoveScene", refused);
      bind<native_editor_graph_new_scene_file>(host, "EditorGraphNewSceneFile", refused);
      bind<native_editor_graph_add_function>(host, "EditorGraphAddFunction", refused);
      bind<native_editor_graph_remove_function>(host, "EditorGraphRemoveFunction", refused);
      bind<native_editor_graph_move_function>(host, "EditorGraphMoveFunction", refused);
      bind<native_editor_graph_set_function>(host, "EditorGraphSetFunction", refused);
      bind<native_editor_graph_can_undo>(host, "EditorGraphCanUndo", refused);
      bind<native_editor_graph_can_redo>(host, "EditorGraphCanRedo", refused);
      bind<native_editor_graph_undo>(host, "EditorGraphUndo", refused);
      bind<native_editor_graph_redo>(host, "EditorGraphRedo", refused);
      bind<native_editor_graph_undo_name>(host, "EditorGraphUndoName", refused);
      bind<native_editor_graph_place>(host, "EditorGraphPlace", refused);
      bind<native_editor_graph_places_begin>(host, "EditorGraphPlacesBegin", refused);
      bind<native_editor_graph_place_set>(host, "EditorGraphPlaceSet", refused);
      bind<native_editor_graph_places_end>(host, "EditorGraphPlacesEnd", refused);
      /// ProjectScripts, ProjectFile: what the engine keeps about the open project that only
      ///  an editor shows. the engine has the functions and binds none of them itself
      bind<native_project_has_file_notice>(host, "EditorProjectHasFileNotice", refused);
      bind<native_project_get_file_notice_error>(host, "EditorProjectGetFileNoticeError", refused);
      bind<native_project_get_file_notice_part_count>(host, "EditorProjectGetFileNoticePartCount", refused);
      bind<native_project_get_file_notice_part>(host, "EditorProjectGetFileNoticePart", refused);
      bind<native_project_get_script_project_path>(host, "EditorProjectGetScriptProjectPath", refused);
      bind<native_project_scripts_building>(host, "EditorProjectScriptsBuilding", refused);
      bind<native_project_scripts_loaded>(host, "EditorProjectScriptsLoaded", refused);
      bind<native_project_has_script_failure>(host, "EditorProjectHasScriptFailure", refused);
      bind<native_project_get_script_failure_project_path>(host, "EditorProjectGetScriptFailureProjectPath", refused);
      bind<native_project_get_script_failure_reason>(host, "EditorProjectGetScriptFailureReason", refused);
      bind<native_project_get_script_failure_details>(host, "EditorProjectGetScriptFailureDetails", refused);
      bind<native_project_script_failure_can_retry>(host, "EditorProjectScriptFailureCanRetry", refused);
      bind<native_project_request_script_rebuild>(host, "EditorProjectRequestScriptRebuild", refused);
      /// LoadRecovery.
      bind<native_editor_recovery_read>(host, "EditorRecoveryRead", refused);
      bind<native_editor_recovery_count>(host, "EditorRecoveryCount", refused);
      bind<native_editor_recovery_text>(host, "EditorRecoveryText", refused);
      bind<native_editor_recovery_kind>(host, "EditorRecoveryKind", refused);
      bind<native_editor_recovery_retry_scene>(host, "EditorRecoveryRetryScene", refused);
      bind<native_editor_recovery_load_again>(host, "EditorRecoveryLoadAgain", refused);
      return refused;
    }

    uint64_t native_editor_selection_revision() {
      return editor != nullptr ? editor->selection_revision() : 0;
    }

    natural_t native_editor_selection_active() {
      return editor != nullptr ? editor->active_selection() : 0;
    }

    void native_editor_selection_get(natural_t* out_ids, int32_t* out_count, int32_t max_count) {
      *out_count = 0;
      if (editor == nullptr || editor->current_selection.scene_ptr == nullptr) {
        return;
      }
      for (const natural_t object_id : editor->current_selection.objects) {
        if (*out_count >= max_count) {
          break;
        }
        out_ids[(*out_count)++] = object_id;
      }
    }

    void native_editor_selection_set(natural_t object_id) {
      if (editor != nullptr) {
        editor->set_selection(object_id);
      }
    }

    void native_editor_selection_add(natural_t object_id) {
      if (editor != nullptr) {
        editor->add_to_selection(object_id);
      }
    }

    void native_editor_selection_remove(natural_t object_id) {
      if (editor != nullptr) {
        editor->remove_from_selection(object_id);
      }
    }

    void native_editor_selection_clear() {
      if (editor != nullptr) {
        editor->clear_selection();
      }
    }

    void native_editor_edits_changed() {
      if (editor != nullptr) {
        editor->notify_scene_edited();
      }
    }

    void native_editor_edits_begin(const char* name) {
      if (editor != nullptr) {
        editor->begin_edit(name != nullptr ? std::string_view{ name } : std::string_view{});
      }
    }

    void native_editor_edits_end() {
      if (editor != nullptr) {
        editor->end_edit();
      }
    }

    void native_editor_edits_drop() {
      if (editor != nullptr) {
        editor->drop_edit();
      }
    }

    nbool32 native_editor_edits_can_undo() {
      return editor != nullptr && editor->can_undo_scene_edit();
    }

    nbool32 native_editor_edits_can_redo() {
      return editor != nullptr && editor->can_redo_scene_edit();
    }

    void native_editor_edits_undo() {
      if (editor != nullptr) {
        editor->undo_scene_edit();
      }
    }

    void native_editor_edits_redo() {
      if (editor != nullptr) {
        editor->redo_scene_edit();
      }
    }

    const char* native_editor_edits_undo_name() {
      return returned_string(editor != nullptr ? editor->editing_history.undo_name() : std::string_view{});
    }

    nbool32 native_editor_edits_has_unsaved() {
      return editor != nullptr && editor->has_unsaved_scene_edits();
    }

    int32_t native_editor_playback_state() {
      const scene* active = editor != nullptr ? editor->current_selection.scene_ptr : nullptr;
      if (active == nullptr) {
        return 0;
      }
      if (active->is_playing()) {
        return 1;
      }
      return active->is_paused() ? 2 : 0;
    }

    void native_editor_playback_command(int32_t command) {
      constexpr std::string_view commands[] = { "play", "pause", "stop" };
      if (editor == nullptr || !editor->send_playback_command || command < 0 || command >= static_cast<int32_t>(std::size(commands))) {
        return;
      }
      editor->send_playback_command(commands[command]);
    }

    nbool32 native_editor_scene_save() {
      return editor != nullptr && editor->save_scene && editor->save_scene();
    }

    nbool32 native_editor_scene_save_copy(const char* path) {
      if (editor == nullptr || !editor->save_scene_copy) {
        return false;
      }
      std::string why;
      const filepath file = script_assets::file_to_write(path != nullptr ? std::string_view{ path } : std::string_view{}, why);
      if (file.empty()) {
        CORE_LOG_ERROR("No copy of the scene was saved: {}", why);
        return false;
      }
      return editor->save_scene_copy(file);
    }

    int32_t native_editor_scenes_read() {
      if (editor == nullptr) {
        return 0;
      }
      editor->listed_scenes.clear();
      if (editor->list_scenes) {
        editor->list_scenes(editor->listed_scenes);
      }
      return static_cast<int32_t>(editor->listed_scenes.size());
    }

    const char* native_editor_scenes_at(int32_t index, natural_t* out_id, nbool32* out_active, nbool32* out_starting) {
      const editor_services::scene_listing* listed = nullptr;
      if (editor != nullptr && index >= 0 && static_cast<size_t>(index) < editor->listed_scenes.size()) {
        listed = &editor->listed_scenes[index];
      }
      *out_id = listed != nullptr ? listed->id : 0;
      *out_active = listed != nullptr && listed->active;
      *out_starting = listed != nullptr && listed->starting;
      return returned_string(listed != nullptr ? std::string_view{ listed->name } : std::string_view{});
    }

    const char* native_editor_scenes_scene_name(int32_t index) {
      if (editor == nullptr || index < 0 || static_cast<size_t>(index) >= editor->listed_scenes.size()) {
        return returned_string({});
      }
      return returned_string(editor->listed_scenes[index].scene_name);
    }

    void native_editor_scenes_activate(natural_t scene_id) {
      if (editor != nullptr && scene_id != 0) {
        editor->pending_scene_activation = scene_id;
      }
    }

    natural_t native_editor_scenes_opening() {
      if (editor == nullptr) {
        return 0;
      }
      /// asked for this frame, it is on its way from the next
      return editor->pending_scene_activation.value_or(editor->opening_scene.value_or(0));
    }

    void native_editor_set_frame_function(void* fn) {
      frame_function = reinterpret_cast<void (*)()>(fn);
    }

    void native_editor_set_command_functions(void* add, void* remove, void* run, void* list) {
      command_add = reinterpret_cast<outside_commands::add_function>(add);
      command_remove = reinterpret_cast<outside_commands::remove_function>(remove);
      command_run = reinterpret_cast<outside_commands::run_function>(run);
      command_list = reinterpret_cast<outside_commands::list_function>(list);
      if (editor != nullptr) {
        editor->commands.set_list(command_add, command_remove, command_run, command_list);
      }
    }

    void native_editor_outside_command_run(uint64_t id) {
      if (editor != nullptr) {
        editor->commands.run_outside(id);
      }
    }

    nbool32 native_editor_outside_command_enabled(uint64_t id) {
      return editor != nullptr && editor->commands.outside_enabled(id);
    }

    void native_editor_command_listed(const char* name, const char* label, const char* keys, nbool32 enabled, nbool32 outside) {
      if (editor == nullptr) {
        return;
      }
      editor->commands.note_listed({
        .name = name != nullptr ? name : "",
        .label = label != nullptr ? label : "",
        .keys = keys != nullptr ? keys : "",
        .enabled = static_cast<bool>(enabled),
        .outside = static_cast<bool>(outside),
      });
    }

    int32_t native_editor_outside_creators(uint64_t* out_revision) {
      *out_revision = editor != nullptr ? editor->asset_creators.revision() : 0;
      return editor != nullptr ? static_cast<int32_t>(editor->asset_creators.count()) : 0;
    }

    const char* native_editor_outside_creator_at(int32_t index, uint64_t* out_id, int32_t* out_order, nbool32 ending) {
      const outside_asset_creators::entry* found = editor != nullptr && index >= 0 ? editor->asset_creators.at(static_cast<size_t>(index)) : nullptr;
      *out_id = found != nullptr ? found->id : 0;
      *out_order = found != nullptr ? found->creator.order : 0;
      if (found == nullptr) {
        return returned_string({});
      }
      return returned_string(static_cast<bool>(ending) ? found->creator.ending : found->creator.menu);
    }

    const char* native_editor_outside_creator_make(uint64_t id, const char* file) {
      if (editor == nullptr) {
        return returned_string("There is no editor to make it.");
      }
      return returned_string(editor->asset_creators.make(id, file != nullptr ? file : ""));
    }

    const char* native_editor_new_asset_file(int32_t kind, const char* file) {
      if (kind < 0 || kind >= static_cast<int32_t>(new_asset_file::NUM_KINDS) || file == nullptr) {
        return returned_string("That is not a kind of file the editor makes.");
      }
      return returned_string(write_new_asset_file(static_cast<new_asset_file>(kind), filepath{ file }));
    }

    void native_editor_set_scene_view_function(void* fn) {
      scene_view_function = reinterpret_cast<void (*)()>(fn);
    }

    bool run_scene_view_function() {
      if (scene_view_function == nullptr) {
        return false;
      }
      scene_view_function();
      return true;
    }

    bool run_editor_frame_function() {
      if (frame_function == nullptr) {
        return false;
      }
      frame_function();
      return true;
    }

  }  // namespace bindings
}  // namespace other
