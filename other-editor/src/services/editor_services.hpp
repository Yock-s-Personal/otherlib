/**
 * \file services/editor_services.hpp
 * what an editor window works with that is not the scene itself: what is selected, and the
 * edits that can be undone. it is the editor's own, apart from the library a game links, so
 * that none of it is in a packaged game; the editor's C# API (Other.Editor) reaches it
 * through the editor's bindings
 **/
#ifndef OTHER_EDITOR_SERVICES_EDITOR_SERVICES_HPP
#define OTHER_EDITOR_SERVICES_EDITOR_SERVICES_HPP

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

#include "math/bounding_box.hpp"

#include "scene/scene.hpp"

#include "services/animation_graph_editor_service.hpp"
#include "services/asset_picture.hpp"
#include "services/compile_service.hpp"
#include "services/edit_stack.hpp"
#include "services/editor_camera.hpp"
#include "services/editor_scripts.hpp"
#include "services/editor_selection.hpp"
#include "services/material_editor_service.hpp"
#include "services/outside_asset_creators.hpp"
#include "services/outside_commands.hpp"
#include "services/prefab_edits.hpp"
#include "services/scene_graph_service.hpp"
#include "services/scene_handles.hpp"
#include "services/surface_graph_editor_service.hpp"
#include "services/thumbnail_cache.hpp"

namespace other {

  /// the small pictures of materials and models, as the driver has drawn them
  struct asset_picture_state {
    /// off, none is made: a material or a model is shown as a plain tile
    bool enabled = true;
    /// how many were drawn; in how many frames one that was ready was put off, for the
    ///  ball, the playing scene or a frame with no room; and in how many frames one was
    ///  drawn together with the ball, which is never
    uint64_t drawn = 0;
    uint64_t put_off = 0;
    uint64_t with_the_ball = 0;
    /// what drawing them took of the frames they were drawn in, all together, as the
    ///  main thread felt it
    double spent_ms = 0.0;
  };

  /// the picture of the material being edited, as the windows ask for it and the driver
  ///  draws it. the driver draws it on a frame in which it is stale and was asked for
  struct material_preview_state {
    /// off, no picture is drawn: an edit is then seen where the material is used, on Save
    bool enabled = true;
    bool stale = true;
    /// frames counted by the driver, and the one a window last asked for the picture in
    uint64_t frame = 0;
    uint64_t asked = 0;
    /// how many times it was drawn
    uint64_t draws = 0;
    /// where the camera is round the ball, in degrees
    float yaw = 35.f;
    float pitch = 18.f;
    /// what the UI draws the picture by, and its size. 0 until it was drawn once
    natural_t texture = 0;
    glm::ivec2 size = { 0, 0 };
  };

  /// the picture of the animation graph being edited, on a model, as its window asks for
  ///  it and the driver draws it: every frame while what it shows moves
  struct graph_preview_state {
    bool enabled = true;
    /// the camera was turned or a value was set by hand: drawn again though it is held
    bool stale = true;
    /// frames counted by the driver, and the one a window last asked for the picture in
    uint64_t frame = 0;
    uint64_t asked = 0;
    uint64_t draws = 0;
    /// where the camera is round the model, in degrees
    float yaw = 35.f;
    float pitch = 12.f;
    natural_t texture = 0;
    glm::ivec2 size = { 0, 0 };
    /// the picture is of an object of the game that plays, and not the preview's own play
    bool followed = false;
    /// a line for the window: what is shown, or why nothing is
    std::string says = "";
  };

  class driver;

  struct editor_services {
    /// the driver that is the editor. null where there is none, as in a test: what needs
    ///  one then answers that there is nothing
    driver* driver_ptr = nullptr;

    selection current_selection;

    void select_object(natural_t object_id);
    void deselect_object(natural_t object_id);

    bool has_selection() const;
    bool multi_select_enabled() const;
    bounding_box get_selection_bounding_box() const;

    /// what the selection is made, by a window or a script. these say at once that it
    ///  changed; what writes current_selection itself is noticed by tick_selection
    void set_selection(natural_t object_id);
    void add_to_selection(natural_t object_id);
    void remove_from_selection(natural_t object_id);
    void clear_selection();
    /// the object the object editor shows: the last one selected. 0 for none
    natural_t active_selection() const;
    /// goes up whenever what is selected changes
    uint64_t selection_revision() const { return selection_changes; }
    /// once per frame: an object that is gone leaves the selection, and a change made by
    ///  writing current_selection is counted
    void tick_selection();

    /// stop's snapshot restore reassigns every runtime id, so the selection is carried
    ///  across a play/stop cycle by the id an object keeps in its scene's file, which two
    ///  objects of one name do not share (same identity rule as undo/redo restores)
    ostd::vector<natural_t> playback_selection_file_ids = {};

    void capture_playback_selection();
    void restore_playback_selection();

    edit_stack editing_history;

    /// snapshot-based edit coalescing: continuous widget edits open a session on first notify,
    ///  committing one {baseline, after} pair once quiet; one action is a begin_edit/end_edit pair
    struct scene_edit_tracker {
      constexpr static uint32_t kIdleFramesToCommit = 12;

      ostd::vector<uint8_t> baseline = {};
      bool session_active = false;
      uint32_t idle_frames = 0;

      /// begin_edit calls that have not ended, and the name the outermost was given
      uint32_t open_edits = 0;
      std::string open_edit_name = "";
    } edit_tracker;

    /// a scene-mutating widget changed this frame (no-op while the scene plays)
    void notify_scene_edited();
    /// once per frame: commits the open edit session after the widgets go quiet
    void tick_edit_tracker();
    /// re-baselines and clears history (scene switched)
    void reset_scene_edit_tracking();
    /// the same for a scene that was made again from outside the history, as when a
    ///  prefab's file changed: no step leads back past it. the scene stays unsaved if it
    ///  was, or is said to be
    void forget_edit_history(bool now_unsaved);

    /// one action that is one undo step, recorded when it ends and not once the widgets go
    ///  quiet: what is changed between the two calls. they nest, and only the outermost
    ///  records. nothing is recorded while the scene plays, or when nothing changed
    void begin_edit(const std::string_view name);
    void end_edit();
    /// ends an action that was put back by hand, as a drag is when it is cancelled:
    ///  nothing is recorded, whatever the scene is now. inside another action that is
    ///  still open it only closes, and the outer one records what it finds
    void drop_edit();

    void undo_scene_edit();
    void redo_scene_edit();
    bool can_undo_scene_edit() const;
    bool can_redo_scene_edit() const;

    /// the history's change count when the active scene was last written to disk
    uint64_t saved_change_count = 0;

    /// true while the active scene holds an edit that is only in memory. an undo back to the
    ///  saved state still counts: the count moved
    bool has_unsaved_scene_edits() const;
    /// the active scene is on disk as it is now
    void mark_scene_saved();

    /// what only a driver can do, set by the one that is the editor. unset, as where there
    ///  is no driver, asking for either does nothing
    std::function<void(const std::string_view)> send_playback_command = nullptr;
    std::function<bool()> save_scene = nullptr;
    std::function<bool(const filepath&)> save_scene_copy = nullptr;

    /// one scene of the project as a list of them shows it
    struct scene_listing {
      natural_t id = 0;
      /// what the project calls it, and what the scene calls itself (its file)
      std::string name = "";
      std::string scene_name = "";
      bool active = false;
      bool starting = false;
      /// only the scene in the editor is, and one that is kept
      bool loaded = false;
    };

    /// set by the driver: the project's scenes in its order, loaded or not
    std::function<void(ostd::vector<scene_listing>&)> list_scenes = nullptr;
    /// what list_scenes gave the last time it was asked
    ostd::vector<scene_listing> listed_scenes = {};
    /// a scene asked to be the active one. the driver makes it so after the frame, when
    ///  no window is in the middle of drawing the scene that goes
    opt<natural_t> pending_scene_activation = std::nullopt;
    /// the one that was asked for and is being loaded: it is the active one once it is
    opt<natural_t> opening_scene = std::nullopt;
    /// scenes that were left with edits that are not saved. each stays loaded, as the
    ///  edits are nowhere else, and is not saved still when it is come back to
    ostd::vector<natural_t> unsaved_scenes = {};

    /// the open project as a compile would see it, and the one compile that can run
    compile_service compile;

    /// the open project's scenes and the ways between them, as the editor changes them
    scene_graph_service scene_graph;

    /// small pictures of image files, for the windows that show a project's files
    thumbnail_cache thumbnails;

    /// small pictures of materials and models: read from their files off the frame, and
    ///  drawn by the driver one a frame at most
    off_frame_cache<prepared_picture> pictures;
    asset_picture_state picture_state;

    /// the material that is being edited: the editor's own copy of it, and its picture
    material_editor_service materials;
    material_preview_state preview;

    /// the animation graph that is being edited: the editor's own copy of it
    animation_graph_editor_service animation_graphs;
    graph_preview_state graph_preview;

    /// the surface graph that is being edited: the editor's own copy of it
    surface_graph_editor_service surface_graphs;

    /// the editor's commands as code that is not C# adds and runs them
    outside_commands commands;
    /// what code that is not C# can make in a folder of the project
    outside_asset_creators asset_creators;
    /// the open project's own editor code, built from its 'editor' folder and loaded
    editor_scripts project_editor_scripts;

    /// the prefabs that changed and the open scenes still made of what they were
    prefab_edits::pending prefab_changes;

    /// the camera the editor's own view of the scene is drawn with, set by the driver, and
    ///  what moves it. null where there is no view, as in a test
    camera* view_camera = nullptr;
    editor_camera_controller camera_controller;
    /// brings what is selected to the middle of the view. false with nothing selected or
    ///  no view
    bool focus_view_on_selection();

    /// that view as its window drew it this frame, said by the window each frame
    struct scene_view_state {
      /// its window is open and in front, so its picture is on the screen
      bool shown = false;
      /// where the picture is on the screen and how big, in the UI's units
      glm::vec2 position = { 0.f, 0.f };
      glm::vec2 size = { 0.f, 0.f };
      /// the pointer is over the picture with nothing in front of it
      bool hovered = false;
      /// the left button was pressed and let go on the picture this frame, the pointer
      ///  not dragged between and alt not held: a drag, and alt, are the camera's
      bool clicked = false;
      /// the ground grid is drawn in it. the user's to switch, and not a thing of the frame
      bool grid = true;
    } view;

    /// a light or a camera, which has nothing of its own to be seen or clicked by: an
    ///  icon stands for it in the view
    struct view_icon {
      enum kind : uint8_t {
        POINT_LIGHT,
        DIRECTION_LIGHT,
        CAMERA,
      };
      natural_t object = 0;
      kind what = POINT_LIGHT;
      /// where its middle is, from the top left of the view's picture
      glm::vec2 place = { 0.f, 0.f };
      bool selected = false;
    };
    /// how far from an icon's middle a click is still on it, in the picture's units
    constexpr static float kIconReach = 12.f;
    /// the icons of the scene's lights and cameras that are in front of the view's camera
    ///  and not hidden, made again each time this is asked
    void collect_view_icons(ostd::vector<view_icon>& icons);

    /// set by the driver: begins loading the asset at a path and gives its id. 0 when
    ///  it cannot be loaded
    std::function<natural_t(const std::string_view)> begin_asset_load = nullptr;
    /// where something dropped at a place of the screen goes: where the ray from there
    ///  meets the scene; where it meets nothing, on the ground; and where it does not meet
    ///  the ground either, a little in front of the camera. none with no view or no scene
    opt<glm::vec3> drop_place(const glm::vec2& screen_place);
    /// makes an object with the model at that path, where the ray from a place of the
    ///  screen meets the scene; where it meets nothing, on the ground, and where it does
    ///  not meet the ground either, a little in front of the camera. the object is named
    ///  for the file, is what is selected afterwards, and is one undo step. 0 when there is
    ///  no view, no scene, or the model cannot be loaded
    natural_t place_model(const std::string_view path, const glm::vec2& screen_place);
    /// gives the object drawn at a place of the screen the material at that path, as one
    ///  undo step. empty when it was done, and otherwise why it was not: nothing is
    ///  there, or what is there has nothing to draw
    std::string assign_material(const std::string_view path, const glm::vec2& screen_place);
    /// the handles the view's tools ask for while its window is drawn
    scene_handles handles;
    /// what a drag goes in steps of while Ctrl is held: metres, degrees, and times the size
    struct snap_steps {
      float move = 0.25f;
      float turn_degrees = 15.f;
      float scale = 0.1f;
    } snaps;

    /// the object drawn at a place of the screen, as the view's camera sees the scene.
    ///  0 when there is none there, or no view
    natural_t pick_in_view(const glm::vec2& screen_place);

    /// set by the driver: shows the system's folder dialog, which answers folder_was_picked
    ///  from a thread of its own, or not at all when it is cancelled
    std::function<void()> show_folder_dialog = nullptr;
    /// asks the user for a folder. false when there is nothing to show a dialog with. the
    ///  answer is taken on a later frame
    bool pick_folder();
    /// the folder that was picked since this was last asked; none when none was, or the
    ///  dialog was cancelled
    opt<std::string> take_picked_folder();
    /// puts an answer where the dialog would: the dialog answers on a thread of its own
    void folder_was_picked(const std::string_view folder);

    /// the same for one file that is there: the system's dialog for opening a file
    std::function<void()> show_file_dialog = nullptr;
    bool pick_file();
    opt<std::string> take_picked_file();
    void file_was_picked(const std::string_view file);

    /// a dialog of the system's moves the folder the whole program works from while it is
    ///  shown, to wherever it is looking, and the engine's paths are written from that
    ///  folder. so the folder is noted when a dialog is shown and put back each frame until
    ///  the dialog has answered: dialog_closed is called by its answer, picked or not, from
    ///  the dialog's own thread
    void dialog_closed();
    void keep_working_folder();

    /// the project file of the project that was last made here; empty when none was. and
    ///  whether the editor was told to open it, which it is only when no project is open
    ///  (the engine does not close one project and open another while it runs) and it was
    ///  made in the folder the editor works from (a project opens from the folder it is in)
    std::string created_project = "";
    bool created_project_opening = false;

   private:
    /// records the scene as it is now against the baseline, when the two differ
    void record_since_baseline(const std::string_view name);

    uint64_t selection_changes = 0;
    ostd::vector<natural_t> selection_seen = {};

    std::mutex picked_mutex;
    opt<std::string> picked_folder = std::nullopt;
    opt<std::string> picked_file = std::nullopt;

    void dialog_shown();
    std::atomic<int32_t> dialogs_shown = 0;
    filepath working_folder;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_EDITOR_SERVICES_HPP
