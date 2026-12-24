/**
 * \file services/editor_bindings.hpp
 * what the editor's C# API (Other.Editor, in OtherEditor.dll) asks the editor. these are
 * the editor's own bindings: they are bound when that assembly has been loaded, by a
 * driver that is an editor, and are not in the library a game links
 **/
#ifndef OTHER_EDITOR_SERVICES_EDITOR_BINDINGS_HPP
#define OTHER_EDITOR_SERVICES_EDITOR_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {

  class dotnet_host;
  struct editor_services;

  namespace bindings {

    /// what the bindings below ask. null while there is no editor: each then answers
    ///  "nothing" and changes nothing
    void set_editor_services(editor_services* services);
    editor_services* get_editor_services();

    /// binds every function below to its field in OtherEditor.dll, which has to be loaded.
    ///  the number that could not be bound; each is said in the log with how its two
    ///  declarations differ
    size_t bind_editor_functions(dotnet_host& host);

    uint64_t native_editor_selection_revision();
    natural_t native_editor_selection_active();
    void native_editor_selection_get(natural_t* out_ids, int32_t* out_count, int32_t max_count);
    void native_editor_selection_set(natural_t object_id);
    void native_editor_selection_add(natural_t object_id);
    void native_editor_selection_remove(natural_t object_id);
    void native_editor_selection_clear();

    void native_editor_edits_changed();
    void native_editor_edits_begin(const char* name);
    void native_editor_edits_end();
    /// ends the action that is open and records nothing
    void native_editor_edits_drop();
    nbool32 native_editor_edits_can_undo();
    nbool32 native_editor_edits_can_redo();
    void native_editor_edits_undo();
    void native_editor_edits_redo();
    const char* native_editor_edits_undo_name();
    nbool32 native_editor_edits_has_unsaved();

    /// 0 stopped, 1 playing, 2 paused
    int32_t native_editor_playback_state();
    /// 0 play, 1 pause, 2 stop
    void native_editor_playback_command(int32_t command);
    nbool32 native_editor_scene_save();
    /// the scene as it is now written to another file, at a path a script's file is
    ///  written by. false with why in the log
    nbool32 native_editor_scene_save_copy(const char* path);

    /// where the camera of the editor's view is, which way it looks and the point it turns
    ///  round, three floats each. false, and nothing written, when there is no view
    nbool32 native_editor_view_camera(float* position, float* direction, float* focus_point);
    /// brings the selection to the middle of the view. false with nothing selected
    nbool32 native_editor_view_focus_selection();
    /// turns the view's camera round the point it turns round, by degrees to the right and down
    void native_editor_view_orbit(float right, float down);
    /// turns it round that point until it looks the given way
    void native_editor_view_look_along(float x, float y, float z);
    /// where the view's picture is on the screen and its size, four floats, and what is
    ///  true of it: bit 0 it is on the screen, bit 1 the pointer is over it, bit 2 it was
    ///  clicked this frame
    uint32_t native_editor_view_state(float* rectangle);
    /// CanvasView: the game's UI as it was last laid out, for whoever edits it in the
    ///  Scene View, where every canvas is in the world. an element's rectangle is in its
    ///  canvas's units from the canvas's bottom left, and so is a canvas's own. a
    ///  canvas's frame is nine floats: where the world has its bottom left corner, and
    ///  what one of its units is in the world along its x and along its y. each is
    ///  false where there is nothing
    nbool32 native_editor_ui_element_rect(natural_t object, natural_t* canvas, float* rectangle);
    nbool32 native_editor_ui_canvas_frame(natural_t canvas, float* frame, float* rectangle);
    /// the ray from the view's camera through a place of the screen, three floats each.
    ///  false when there is no view
    nbool32 native_editor_view_ray(float x, float y, float* origin, float* direction);
    /// where a point of the world is on the screen, two floats. false when it is behind
    ///  the camera, or there is no view
    nbool32 native_editor_view_place(float x, float y, float z, float* place);
    /// how much of the world one unit of the screen covers at that point's distance
    float native_editor_view_pixel_size(float x, float y, float z);
    /// the id of the object drawn at a place of the screen. 0 for none
    uint64_t native_editor_view_pick(float x, float y);
    /// whether the ground grid is drawn in the view. shown is 1 to show it, 0 to hide it,
    ///  and anything else to only ask
    nbool32 native_editor_view_grid(int32_t shown);
    /// makes an object with the model at that path where the ray from a place of the
    ///  screen meets the scene, selects it, and gives its id. 0 when it could not
    uint64_t native_editor_view_place_model(const char* path, float x, float y);

    /// the handles of the view's tools. each is asked for every frame its tool runs, by an
    ///  id of its own, and answers with handle_flags; vectors are three floats. they
    ///  answer 0 and draw nothing when the view's tools are not being run
    /// bit 0: some handle is hot. bit 1: one is being dragged
    uint32_t native_editor_handles_state();
    /// what a drag goes in steps of while it snaps: metres, degrees, times the size
    void native_editor_handles_snaps(float* move, float* turn_degrees, float* scale);
    uint32_t native_editor_handles_slide_axis(uint64_t id, float* position, float* axis, float reach, float snap);
    uint32_t native_editor_handles_slide_plane(uint64_t id, float* position, float* u, float* v, float near_edge, float far_edge, float snap);
    /// low_high is the rectangle's min and max, four floats, and part two integers
    uint32_t native_editor_handles_rect(uint64_t id, float* origin, float* u, float* v, float* low_high, float smallest, int32_t* part);
    uint32_t native_editor_handles_turn(uint64_t id, float* centre, float* axis, float radius, float* angle, float snap, uint32_t near_half_only);
    /// from the centre of the ring being turned towards where it was taken hold of, three
    ///  floats. false, and nothing written, when no handle is being dragged
    nbool32 native_editor_handles_grab_direction(float* direction);
    uint32_t native_editor_handles_stretch_axis(uint64_t id, float* centre, float* axis, float reach, float* factor, float snap);
    uint32_t native_editor_handles_stretch_all(uint64_t id, float* centre, float radius_pixels, float* factor, float snap);
    /// shapes of the world drawn over the view's picture, in front of everything in it.
    ///  color is as ImGui packs one; a thickness and a dot's radius are in the UI's units
    void native_editor_handles_line(float* a, float* b, uint32_t color, float thickness);
    void native_editor_handles_arrow(float* from, float* to, uint32_t color, float thickness);
    void native_editor_handles_circle(float* centre, float* axis, float radius, uint32_t color, float thickness);
    /// part of a circle round an axis: from the direction `start`, which is square to the
    ///  axis, so many radians counter-clockwise seen from where the axis points. the pie is
    ///  that part filled in, to the centre
    void native_editor_handles_arc(float* centre, float* axis, float* start, float radians, float radius, uint32_t color, float thickness);
    void native_editor_handles_pie(float* centre, float* axis, float* start, float radians, float radius, uint32_t color);
    void native_editor_handles_quad(float* a, float* b, float* c, float* d, uint32_t color);
    void native_editor_handles_dot(float* at, float radius_pixels, uint32_t color);
    void native_editor_handles_label(float* at, const char* text, uint32_t color);

    /// the four functions the C# command list hands the editor when the list is there, and
    ///  takes back (as nulls) before it goes: how a command whose code is not C#'s is put
    ///  in the list, taken out, run by its name, and how the list is read. see
    ///  services/outside_commands.hpp for what each is
    void native_editor_set_command_functions(void* add, void* remove, void* run, void* list);
    /// what the list calls for a command it was given from outside C#
    void native_editor_outside_command_run(uint64_t id);
    nbool32 native_editor_outside_command_enabled(uint64_t id);
    /// one command of the list, said while the list is being read
    void native_editor_command_listed(const char* name, const char* label, const char* keys, nbool32 enabled, nbool32 outside);

    /// what code that is not C#'s can make in a folder, as the C# list of what can be made
    ///  reads it: how many there are and the number that changes when they do, one of them
    ///  (its menu, or its ending), and one asked to make a file. see
    ///  services/outside_asset_creators.hpp
    int32_t native_editor_outside_creators(uint64_t* out_revision);
    const char* native_editor_outside_creator_at(int32_t index, uint64_t* out_id, int32_t* out_order, nbool32 ending);
    /// why it was not made. empty when it was
    const char* native_editor_outside_creator_make(uint64_t id, const char* file);
    /// the first file of a kind the editor makes itself, written to file and named for it.
    ///  kind is a new_asset_file (services/new_asset_files.hpp). why not, when not
    const char* native_editor_new_asset_file(int32_t kind, const char* file);

    /// fn is a void (*)(), called while the view's window is drawn, after its picture:
    ///  where the C# side runs its scene tools. null for none
    void native_editor_set_scene_view_function(void* fn);
    /// called by the view's window. false when there is nothing to call
    bool run_scene_view_function();

    /// reads the project's scenes again and says how many there are. at and scene_name
    ///  then answer from what was read: at gives the name the project has for the scene
    int32_t native_editor_scenes_read();
    const char* native_editor_scenes_at(int32_t index, natural_t* out_id, nbool32* out_active, nbool32* out_starting);
    const char* native_editor_scenes_scene_name(int32_t index);
    /// asks for that scene to be the active one; it is after the frame, or once it is
    ///  loaded where it was not
    void native_editor_scenes_activate(natural_t scene_id);
    /// the scene that was asked for and is being loaded. 0 for none
    natural_t native_editor_scenes_opening();

    /// what EditorCompileText and EditorCompileCount are asked for: the first five, the
    ///  two sizes and the scripts' configuration are one text each, the rest are lists.
    ///  \note CompileText in C# is the same list in the same order
    enum class compile_text : int32_t {
      PROJECT_FILE,
      PUBLIC_NAME,
      OUTPUT_FOLDER,
      STARTING_SCENE,
      MAIN_PIPELINE,
      SCENES,
      PIPELINES,
      VM_SOURCES,
      HOOKS,
      PROBLEMS,
      LEFT_OUT,
      LEFT_OUT_SIZE,
      REPORT_PACKAGE,
      REPORT_ERRORS,
      REPORT_WARNINGS,
      REPORT_LEFT_OUT,
      REPORT_LEFT_OUT_SIZE,
      SCRIPTS_CONFIGURATION,
      KEEP,
    };

    /// once a frame by the window that shows a compile: a compile_service::state, and the
    ///  stamp that moves when any text below is not what it was
    int32_t native_editor_compile_poll(uint64_t* out_stamp);
    /// reads the open project again
    void native_editor_compile_refresh();
    int32_t native_editor_compile_count(int32_t what);
    const char* native_editor_compile_text(int32_t what, int32_t index);
    /// why a public name cannot be used; empty when it can
    const char* native_editor_compile_name_problem(const char* public_name);
    /// kind is a package_config and scripts a compile_service::scripts_choice. empty when
    ///  the compile started, otherwise why it did not
    const char* native_editor_compile_start(const char* public_name, const char* output_folder, const char* starting_scene, const char* main_pipeline, int32_t kind, int32_t scripts);
    /// true while a compile runs: how many of its stages are done, and whether it was told to stop
    nbool32 native_editor_compile_progress(int32_t* out_stage, int32_t* out_stages, nbool32* out_cancelling);
    const char* native_editor_compile_stage_label();
    /// [package] keep of the open project written as those patterns, one a line, in place
    ///  of what its file has. empty when it is done, otherwise why not
    const char* native_editor_compile_set_keep(const char* patterns);
    void native_editor_compile_cancel();
    /// a compile_service::result: what came of the last compile
    int32_t native_editor_compile_result();

    /// the system's folder dialog. the folder is taken on a later frame, once: false until
    ///  one was picked
    nbool32 native_editor_pick_folder();
    nbool32 native_editor_take_picked_folder(char* out_path, int32_t capacity);
    /// the same for a file that is there
    nbool32 native_editor_pick_file();
    nbool32 native_editor_take_picked_file(char* out_path, int32_t capacity);

    /// the small picture of an image file, asked for each frame it is shown, with when the
    ///  file was written as whoever lists it has it. what the UI draws an image by, and
    ///  its size; 0 until it is made. the state is thumbnail_cache::state
    natural_t native_editor_thumbnail(const char* file, int64_t modified, int32_t* out_width, int32_t* out_height, int32_t* out_state);
    /// the material the editor is changing: a copy of what its file holds, which is the
    ///  editor's own until it is saved. each that answers text answers empty when it was
    ///  done, and otherwise why it was not
    const char* native_editor_material_open(const char* file);
    void native_editor_material_close();
    /// bit 0 one is open, 1 the copy is not what the file holds, 2 the file was written
    ///  by something else while the copy has changes, 3 and 4 a step can be undone, redone
    uint32_t native_editor_material_state(uint64_t* out_revision);
    const char* native_editor_material_file();
    const char* native_editor_material_name();
    /// the parameters, the pipeline's layout's first: listed by the count, then asked for
    ///  by place. a value is four floats; flags: bit 0 the material says it, 1 the layout has it
    int32_t native_editor_material_row_count();
    const char* native_editor_material_row_at(int32_t index, int32_t* out_kind, uint32_t* out_flags, float* out_value, float* out_otherwise);
    int32_t native_editor_material_slot_count();
    const char* native_editor_material_slot_at(int32_t index, nbool32* out_in_layout);
    const char* native_editor_material_slot_path(int32_t index);
    const char* native_editor_material_set(const char* name, int32_t kind, const float* value);
    const char* native_editor_material_unset(const char* name);
    const char* native_editor_material_set_texture(const char* slot, const char* path);
    /// a slot of the material's own shader, of those last counted
    nbool32 native_editor_material_slot_in_surface(int32_t index);
    /// the material's own shader as its file names it, and giving it another. empty: none
    const char* native_editor_material_surface();
    const char* native_editor_material_set_surface(const char* path);
    void native_editor_material_step_begin(const char* name);
    void native_editor_material_step_end();
    void native_editor_material_undo();
    void native_editor_material_redo();
    const char* native_editor_material_undo_name();
    const char* native_editor_material_save();
    nbool32 native_editor_material_check_disk();
    const char* native_editor_material_reload();
    void native_editor_material_keep_copy();
    /// a new material's file, with the layout's own values said in it
    const char* native_editor_material_create(const char* file);
    /// gives the object drawn at a place of the screen the material of that file
    const char* native_editor_material_assign(const char* file, float x, float y);
    /// the picture of the copy on a ball: what the UI draws it by and its size. asking is
    ///  what has it drawn. flags: bit 0 the picture is on, 1 it is to be drawn again
    natural_t native_editor_material_preview(int32_t* out_width, int32_t* out_height, uint32_t* out_flags);
    /// turns the picture's camera round the ball, in degrees
    void native_editor_material_preview_turn(float right, float up);
    /// how many times the picture was drawn since the editor started
    uint64_t native_editor_material_preview_draws();

    /// the small picture of a material's or a model's file, asked for each frame it is
    ///  shown, as native_editor_thumbnail is asked. its first row is at the bottom
    natural_t native_editor_asset_picture(const char* file, int64_t modified, int32_t* out_width, int32_t* out_height, int32_t* out_state);
    /// how many pictures were drawn, in how many frames one was put off, and in how many
    ///  one was drawn with the material editor's ball. false when pictures are turned off
    nbool32 native_editor_asset_picture_counts(uint64_t* out_drawn, uint64_t* out_put_off, uint64_t* out_with_the_ball, double* out_spent_ms);

    /// the system's file explorer with that file picked out; a folder is opened itself
    nbool32 native_editor_show_in_file_explorer(const char* path);
    /// hands a file to whatever the system opens its kind with
    nbool32 native_editor_open_with_system(const char* path);

    /// makes a project as `oecli create` does, in a folder of its name inside that folder.
    ///  empty when it was made, otherwise why it was not. the editor opens it when no
    ///  project is open and it was made in the folder the editor works from; opening says
    ///  whether it was told to
    const char* native_editor_create_project(const char* name, const char* folder, const char* author, const char* description);
    const char* native_editor_created_project();
    nbool32 native_editor_created_project_opening();

    /// the open project's scenes and the ways between them, as a thing that is edited.
    ///  the number goes up when the graph, or where its nodes are, is not what it was
    uint64_t native_editor_graph_revision();
    nbool32 native_editor_graph_has_project();
    int32_t native_editor_graph_scene_count();
    /// the scene's name. flags: bit 0 it is the starting scene, bit 1 it is the scene in
    ///  the editor. state is a scene_load_state
    const char* native_editor_graph_scene_at(int32_t index, uint32_t* out_flags, int32_t* out_state);
    const char* native_editor_graph_scene_path(int32_t index);
    int32_t native_editor_graph_transition_count();
    /// the two scenes by their place in the list of scenes
    nbool32 native_editor_graph_transition_at(int32_t index, int32_t* out_from, int32_t* out_to, nbool32* out_when_asked);
    /// a list of functions is named by its scene, the scene its edge leads to (empty for
    ///  the scene's own list), and whether it is the list on the way in. a language is a
    ///  transition_function::language. there says whether the function can be run now
    int32_t native_editor_graph_function_count(const char* scene, const char* leads_to, nbool32 on_enter);
    const char* native_editor_graph_function_at(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index, int32_t* out_language, nbool32* out_there);
    /// what the project file says wrong about its graph
    int32_t native_editor_graph_problem_count();
    const char* native_editor_graph_problem_at(int32_t index);
    /// what the project's command-language sources handle of a change of scene. count
    ///  reads them; at gives the scene and other the scene at the other end, empty for all
    int32_t native_editor_graph_handler_count();
    const char* native_editor_graph_handler_at(int32_t index, nbool32* out_on_enter);
    const char* native_editor_graph_handler_other(int32_t index);
    /// the functions of a language that the project has for a transition to name. count
    ///  reads them; C#'s are listed in C#
    int32_t native_editor_graph_known_function_count(int32_t language);
    const char* native_editor_graph_known_function_at(int32_t index);
    nbool32 native_editor_graph_has_function(int32_t language, const char* name);
    /// each change answers empty when it was made and written to the project file,
    ///  otherwise why it was not. between step_begin and step_end they are one undo step
    void native_editor_graph_step_begin(const char* step);
    const char* native_editor_graph_step_end();
    const char* native_editor_graph_add_transition(const char* from, const char* to);
    const char* native_editor_graph_remove_transition(const char* from, const char* to);
    const char* native_editor_graph_set_when_asked(const char* from, const char* to, nbool32 when_asked);
    const char* native_editor_graph_set_starting(const char* name);
    const char* native_editor_graph_rename_scene(const char* name, const char* new_name);
    /// a scene of a file that is there; a scene that is new, whose file is written under
    ///  the project's assets/scenes; a scene out of the project, its file left where it is
    const char* native_editor_graph_add_scene(const char* name, const char* file);
    const char* native_editor_graph_add_new_scene(const char* name);
    const char* native_editor_graph_remove_scene(const char* name);
    /// the file a new scene of that name would be written to
    const char* native_editor_graph_new_scene_file(const char* name);
    const char* native_editor_graph_add_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t language, const char* name);
    const char* native_editor_graph_remove_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index);
    const char* native_editor_graph_move_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index, int32_t to);
    const char* native_editor_graph_set_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index, int32_t language, const char* name);
    /// the graph's own undo
    nbool32 native_editor_graph_can_undo();
    nbool32 native_editor_graph_can_redo();
    void native_editor_graph_undo();
    void native_editor_graph_redo();
    const char* native_editor_graph_undo_name();
    /// where a scene's node is drawn, two floats. false when it has no place yet
    nbool32 native_editor_graph_place(const char* name, float* out_position);
    /// places are said between begin and end. recorded, they are a person's and one undo
    ///  step; otherwise they are where the canvas put the nodes by itself
    void native_editor_graph_places_begin();
    void native_editor_graph_place_set(const char* name, float x, float y);
    void native_editor_graph_places_end(const char* step, nbool32 recorded);

    /// the animation graph the editor is changing: a copy of what its file holds, which
    ///  is the editor's own until it is saved. each that answers text answers empty when
    ///  it was done, and otherwise why it was not
    const char* native_editor_animation_graph_open(const char* file);
    void native_editor_animation_graph_close();
    /// bit 0 one is open, 1 the copy is not what the file holds, 2 the file was written
    ///  by something else while the copy has changes, 3 and 4 a step can be undone, redone
    uint32_t native_editor_animation_graph_state(uint64_t* out_revision);
    const char* native_editor_animation_graph_file();
    const char* native_editor_animation_graph_name();
    /// what is wrong with the copy, a line each. one with any is not saved
    const char* native_editor_animation_graph_problems();
    const char* native_editor_animation_graph_save();
    nbool32 native_editor_animation_graph_check_disk();
    const char* native_editor_animation_graph_reload();
    void native_editor_animation_graph_keep_copy();
    const char* native_editor_animation_graph_create(const char* file);
    void native_editor_animation_graph_undo();
    void native_editor_animation_graph_redo();
    const char* native_editor_animation_graph_undo_name();
    void native_editor_animation_graph_step_begin(const char* name);
    void native_editor_animation_graph_step_end();
    /// the copy's parts, each by its place in its list. a name comes back, and the rest
    ///  through the pointers. a state's flags: bit 0 it loops, 1 it is the entry. a
    ///  state's text: 0 its clip's name, 1 its clip's path, 2 the parameter it blends by
    int32_t native_editor_animation_graph_parameter_count();
    const char* native_editor_animation_graph_parameter_at(int32_t index, int32_t* out_kind, float* out_starts_at);
    int32_t native_editor_animation_graph_state_count();
    const char* native_editor_animation_graph_state_at(int32_t index, float* out_speed, uint32_t* out_flags, int32_t* out_blend_clips);
    const char* native_editor_animation_graph_state_text(int32_t index, int32_t what);
    const char* native_editor_animation_graph_blend_clip_at(int32_t state, int32_t index, float* out_at, nbool32 path);
    int32_t native_editor_animation_graph_transition_count();
    /// the state it leaves, empty for any, or with to the state it enters
    const char* native_editor_animation_graph_transition_at(int32_t index, float* out_exit_time, float* out_length, int32_t* out_conditions, nbool32 to);
    const char* native_editor_animation_graph_condition_at(int32_t transition, int32_t index, int32_t* out_how, float* out_value);
    const char* native_editor_animation_graph_add_parameter(const char* name, int32_t kind);
    const char* native_editor_animation_graph_remove_parameter(int32_t index);
    const char* native_editor_animation_graph_rename_parameter(int32_t index, const char* name);
    const char* native_editor_animation_graph_set_parameter(int32_t index, int32_t kind, float starts_at);
    /// placed, its node goes at x and y
    const char* native_editor_animation_graph_add_state(const char* name, float x, float y, nbool32 placed);
    const char* native_editor_animation_graph_remove_state(int32_t index);
    const char* native_editor_animation_graph_rename_state(int32_t index, const char* name);
    const char* native_editor_animation_graph_set_state(int32_t index, float speed, nbool32 looping);
    /// blend_clip -1 is the state's own clip. with a path the clip is that file's
    const char* native_editor_animation_graph_set_clip(int32_t state, int32_t blend_clip, const char* name, const char* path);
    const char* native_editor_animation_graph_set_blend_by(int32_t state, const char* parameter);
    const char* native_editor_animation_graph_add_blend_clip(int32_t state);
    const char* native_editor_animation_graph_remove_blend_clip(int32_t state, int32_t index);
    const char* native_editor_animation_graph_set_blend_at(int32_t state, int32_t index, float blend_at);
    const char* native_editor_animation_graph_set_entry(int32_t state);
    /// from empty: from any state
    const char* native_editor_animation_graph_add_transition(const char* from, const char* to);
    const char* native_editor_animation_graph_remove_transition(int32_t index);
    const char* native_editor_animation_graph_remove_link(const char* from, const char* to);
    const char* native_editor_animation_graph_move_transition(int32_t index, int32_t by);
    const char* native_editor_animation_graph_set_transition(int32_t index, float exit_time, float length);
    const char* native_editor_animation_graph_add_condition(int32_t transition);
    const char* native_editor_animation_graph_remove_condition(int32_t transition, int32_t index);
    const char* native_editor_animation_graph_set_condition(int32_t transition, int32_t index, const char* parameter, int32_t how, float value);
    /// where a state's node is drawn, as the scene graph's places are
    nbool32 native_editor_animation_graph_place(const char* node, float* out_position);
    void native_editor_animation_graph_places_begin();
    void native_editor_animation_graph_place_set(const char* node, float x, float y);
    void native_editor_animation_graph_places_end(const char* step, nbool32 recorded);
    /// while a game plays and a selected object runs the graph that is open: how far its
    ///  state and its transition are. the text is 0 its state, 1 the state it is entering,
    ///  2 the object's name. a parameter is the object's, and set, it is set on the object
    nbool32 native_editor_animation_graph_live(float* out_phase, float* out_faded);
    const char* native_editor_animation_graph_live_text(int32_t which);
    nbool32 native_editor_animation_graph_live_value(const char* parameter, float* out_value);
    nbool32 native_editor_animation_graph_live_set(const char* parameter, float value);
    /// the picture of the graph on a model, asked for in each frame it is shown in. the
    ///  flags: 1 it is not turned off, 2 the copy plays on its own, 4 the picture is of an
    ///  object of the game. a command is 0 play, 1 hold, 2 begin again. the text is 0 what
    ///  is shown or why nothing is, 1 the model that was picked
    natural_t native_editor_animation_graph_preview(int32_t* out_width, int32_t* out_height, uint32_t* out_flags);
    void native_editor_animation_graph_preview_turn(float right, float up);
    uint64_t native_editor_animation_graph_preview_draws();
    void native_editor_animation_graph_preview_command(int32_t command);
    const char* native_editor_animation_graph_preview_text(int32_t which);
    void native_editor_animation_graph_preview_set_model(const char* model);

    /// the surface graph the editor is changing: a copy of what its file holds, which is
    ///  the editor's own until it is saved. each that answers text answers empty when it
    ///  was done, and otherwise why it was not. state: as the animation graph's
    const char* native_editor_surface_graph_open(const char* file);
    void native_editor_surface_graph_close();
    uint32_t native_editor_surface_graph_state(uint64_t* out_revision);
    /// 0 its file, 1 its name, 2 the `.surface` text it would write, 3 what is wrong with
    ///  it (a line each: the node's id, a tab, the words), 4 the undo's name, 5 the
    ///  `.surface` file a save writes
    const char* native_editor_surface_graph_text(int32_t what);
    const char* native_editor_surface_graph_save();
    nbool32 native_editor_surface_graph_check_disk();
    const char* native_editor_surface_graph_reload();
    void native_editor_surface_graph_keep_copy();
    const char* native_editor_surface_graph_create(const char* file);
    void native_editor_surface_graph_undo();
    void native_editor_surface_graph_redo();
    void native_editor_surface_graph_step_begin(const char* name);
    void native_editor_surface_graph_step_end();
    /// the kinds of node there are. what: 0 the word a file has, 1 its title, 2 its
    ///  group. flags: the kind's own in the low byte, then the least and the most numbers
    ///  one of a chosen size is, then its line's width
    int32_t native_editor_surface_graph_kind_count();
    const char* native_editor_surface_graph_kind_at(int32_t index, int32_t what, uint32_t* out_flags);
    /// the copy's nodes: a node's id, with its kind, its place (2), its value (4), its
    ///  size and how many inputs and outputs it has
    int32_t native_editor_surface_graph_node_count();
    uint64_t native_editor_surface_graph_node_at(int32_t index, int32_t* out_kind, float* out_place, float* out_value, int32_t* out_size, int32_t* out_inputs, int32_t* out_outputs);
    /// 0 its uniform's name, 1 its code
    const char* native_editor_surface_graph_node_text(uint64_t id, int32_t what);
    /// an input's name, with what is joined to it (a node and which of its outputs; 0
    ///  none), its own value (4), how many numbers are typed for it, and flags: 1 it has
    ///  a value to type while nothing is joined
    const char* native_editor_surface_graph_input_at(uint64_t id, int32_t input, uint64_t* out_from, int32_t* out_output, float* out_value, int32_t* out_width, uint32_t* out_flags);
    /// an output's name, and how many numbers it is as the graph stands
    const char* native_editor_surface_graph_output_at(uint64_t id, int32_t output, int32_t* out_width);
    const char* native_editor_surface_graph_add_node(const char* kind, float x, float y, uint64_t* out_id);
    const char* native_editor_surface_graph_remove_node(uint64_t id);
    const char* native_editor_surface_graph_link(uint64_t from, int32_t output, uint64_t to, int32_t input);
    const char* native_editor_surface_graph_unlink(uint64_t to, int32_t input);
    /// what: 0 its uniform's name, 1 its code
    const char* native_editor_surface_graph_set_text(uint64_t id, int32_t what, const char* text);
    /// input below 0: the node's own value
    const char* native_editor_surface_graph_set_value(uint64_t id, int32_t input, float x, float y, float z, float w);
    const char* native_editor_surface_graph_set_size(uint64_t id, int32_t size);
    const char* native_editor_surface_graph_move(uint64_t id, float x, float y);

    /// Prefabs: what an object is to a prefab. the answer is the prefab's path, and
    ///  after it a line for each thing that differs: the object, the component, the field
    ///  and whether the component was added, with a tab between. flags: bits 0 and 1 the
    ///  part it is (0 none, 1 the top, 2 under it), bit 2 the prefab can be read, bit 3 the
    ///  instance is still the prefab's shape
    const char* native_editor_prefab_state(natural_t object, natural_t* out_top, uint32_t* out_flags);
    /// the file that was made, or with out_made false why none was
    const char* native_editor_prefab_make(natural_t object, const char* folder, nbool32* out_made);
    natural_t native_editor_prefab_place(const char* path, natural_t parent);
    /// each answers with nothing when it was done, and otherwise with why it was not
    const char* native_editor_prefab_put_back(natural_t object, const char* component, const char* field);
    const char* native_editor_prefab_write(natural_t object, const char* component, const char* field);
    void native_editor_prefab_cut_loose(natural_t object);

    /// what could not be loaded and can be tried again. read copies it and answers a
    ///  number that goes up when it is not what it was; count, text and kind then answer
    ///  from what was read. list: 0 the project's load errors (their kind is what they
    ///  are about), 1 the scenes it dropped, 2 the assets whose last load failed. field:
    ///  0 a name, 1 a path, 2 what was said
    uint64_t native_editor_recovery_read();
    int32_t native_editor_recovery_count(int32_t list);
    const char* native_editor_recovery_text(int32_t list, int32_t index, int32_t field);
    int32_t native_editor_recovery_kind(int32_t list, int32_t index);
    /// empty when the scene is one of the project's again, otherwise why it is not
    const char* native_editor_recovery_retry_scene(const char* name);
    /// false when there is nothing of that file to load again
    nbool32 native_editor_recovery_load_again(const char* path);

    /// Type names: the names of a listed kind that more than one loaded script assembly
    ///  has a type of. a line for each: the name, its kind, the assembly its answer
    ///  names or nothing, and then each assembly that has it, the rule's first, with whose
    ///  it is (0 the project's, 1 the editor's, 2 the engine's), with a tab between
    uint64_t native_editor_type_names_stamp();
    const char* native_editor_type_names_shared();
    /// the answers the project file has: a line for each, the name and the assembly
    const char* native_editor_type_names_kept();
    /// writes the answer into the project file, which is read again at once; no assembly
    ///  takes the answer away. nothing when it was done, and otherwise why it was not
    const char* native_editor_type_names_choose(const char* name, const char* assembly);

    /// fn is a void (*)(), called once a frame while the UI is drawn: where the C# side
    ///  checks its commands' keys. null for none
    void native_editor_set_frame_function(void* fn);
    /// called by the editor inside the UI's frame. false when there is nothing to call
    bool run_editor_frame_function();

  }  // namespace bindings
}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_EDITOR_BINDINGS_HPP
