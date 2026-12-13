/**
 * \file driver/systems/scene_system.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_SCENE_SYSTEM_HPP
#define OTHERLIB_DRIVER_SYSTEMS_SCENE_SYSTEM_HPP

#include "core/value.hpp"

#include "object/component_registry.hpp"
#include "scene/scene.hpp"
#include "scene/scene_graph.hpp"

#include "driver/systems/core_system.hpp"
#include "project/project.hpp"
#include "project/scene_transitions.hpp"

namespace other {

  class event_system;

  /// raised once when a clip that does not loop comes to its end: the object and the
  ///  clip's name. not raised for one a script stopped
  constexpr inline std::string_view kAnimationFinishedEvent = "animation.finished";
  /// tells the clips that came to their end in the scene's last update
  void raise_animation_ends(event_system& events, const scene& active);
  /// raised when an object's animation graph comes to a state, and when it goes from
  ///  one: the object and the state's name. a state a transition enters is entered when
  ///  the transition is over
  constexpr inline std::string_view kAnimationStateEnteredEvent = "animation.state-entered";
  constexpr inline std::string_view kAnimationStateLeftEvent = "animation.state-left";
  /// tells the states the scene's graphs left and entered in its last update
  void raise_animation_state_changes(event_system& events, const scene& active);

  class OTHER_CLASS scene_system : public core_system<scene_system> {
   public:
    scene_system(driver* driver_instance)
        : core_system(driver_instance, driver_system_type::SCENE_DRIVER_SYSTEM) {}
    virtual ~scene_system() = default;

    std::string name() const override { return "Scene Driver System"; }

    void initialize(driver_kernel* kernel) override;
    void tick(driver_kernel* kernel, double dt) override;
    void shutdown(driver_kernel* kernel) override;

    void load_project_scene_graph(project& p);

    natural_t add_scene_to_scene_graph(const filepath& scene_path);
    natural_t create_empty_scene(const std::string_view name, bool add_asset = true);
    natural_t get_id_of_scene(const std::string_view name);
    scene* get_scene(natural_t id);

    /// what every language is given when it asks: the VM's scene device and Lua read these
    ///  two. the id of the loaded scene that calls itself that, or else of the scene the
    ///  project gives that name, loaded or not. 0 when there is neither
    natural_t id_of_project_scene(const std::string_view name);
    /// 0 when no scene is the active one
    natural_t active_scene_id() const;

    void set_scene_to_active(natural_t scene_id);
    void unload_active_scene();

    /// asks for the project's scene of that name to become the active one. a change follows
    ///  an edge of the project's scene graph or is refused, and a refusal is said in the
    ///  log. one that is accepted is carried out at the start of the next tick, when
    ///  nothing is in the middle of the scene that goes: the functions on the way out, the
    ///  scene left, the other entered, the functions on the way in
    scene_change_answer request_scene_change(const std::string_view scene_name);
    /// the same for a change that names the edge it follows: refused as having no edge when
    ///  the active scene is not the one that edge leaves
    scene_change_answer request_scene_change_along(const std::string_view from, const std::string_view to);
    inline bool scene_change_waiting() const { return waiting_change.has_value(); }

    /// asks for a scene an edge leads to from the active scene to be loaded, which an edge
    ///  that loads only when asked needs. false, with the reason in the log, when the
    ///  project has no such scene or no edge leads to it. it is kept while such an edge does
    bool request_scene_load(const std::string_view scene_name);
    /// where the project's scene of that name is. UNKNOWN when the project has none
    scene_load_state load_state_of(const std::string_view scene_name);
    /// the same by its id
    scene_load_state load_state_of(natural_t scene_id);
    /// a scene of the project that is kept is loaded, and stays so, whatever is active and
    ///  whatever the edges say: one a driver is on its way to, or is not done with
    void keep_scene(natural_t scene_id, bool keep);
    inline bool keeps_scene(natural_t scene_id) const { return std::ranges::contains(kept_scenes, scene_id); }
    /// what is to be loaded is worked out again at the start of the next tick
    inline void scene_graph_changed() { graph_stale = true; }
    /// the scene a play was started in by hand, which a stop comes back to. 0 for none
    inline natural_t play_began_in_scene() const { return play_began_in; }
    /// scenes that are no longer the project's are let go: one that is loaded is unloaded,
    ///  and one that is still on its way is unloaded when it arrives
    void let_go_of_scenes(std::span<const project::scene_that_left> left);
    /// says in the log each function the project's scene graph names that is not there
    void check_transition_functions();
    /// runs each function a button names, in order, with the object that was clicked.
    ///  one that is not there or fails is said in the log, and the rest are run
    void run_click_functions(scene& s, natural_t button_object);
    /// whether a function a transition names is there to be run now
    bool has_transition_function(const transition_function& function);
    /// whether a component of any scene that is loaded has the asset in a field
    bool names_asset(natural_t asset_id);

    void push_scene_object_to_context_stack(scene_object* object);
    scene_object* pop_scene_object_from_context_stack();

    inline scene* get_active_scene() { return active_scene; }
    scene_graph& get_scene_graph();

    inline component_registry& get_component_registry() {
      OTHER_ASSERT(component_reg != nullptr, "Component registry is not initialized in scene system.");
      return *component_reg;
    }

   private:
    constexpr inline static natural_t kObjectContextStackSize = 16;
    size_t context_stack_top = 0;
    scene_object* context_stack[kObjectContextStackSize] = { nullptr };

    scope<component_registry> component_reg = nullptr;

    scene* active_scene = nullptr;
    scope<scene_graph> project_scene_graph = nullptr;

    /// a change that was accepted and has not been carried out
    struct accepted_change {
      scene_change_plan plan;
      natural_t to_id = 0;
      /// the scene it leads to was not loaded when it was asked for: it happens on the
      ///  tick that scene is ready, and the game goes on until then
      bool waits_for_load = false;
    };
    /// what is loaded may not be what the graph wants for the active scene
    bool graph_stale = false;
    /// the files the loaded scenes need are worked out again with the graph
    bool roots_stale = false;
    /// scenes that left the project while they were being loaded
    ostd::vector<natural_t> leaving_scenes;
    ostd::vector<natural_t> kept_scenes;
    /// loads what the graph wants for the active scene and is not loaded, and unloads what
    ///  it does not want and is
    void follow_scene_graph();
    void settle_waiting_change();
    opt<accepted_change> waiting_change;
    /// the scene a play was started in by hand, for a stop to come back to. 0 for none
    natural_t play_began_in = 0;

    void carry_out_scene_change();
    /// what the project's command-language sources handle of a change of scene. other is
    ///  empty for the handlers of every way out of, or into, the scene
    void run_scene_handlers(bool leaving, const std::string_view scene_name, const std::string_view other_name, natural_t from_id, natural_t to_id);
    /// scene_name is the scene the function is run for and other_name the other end of the
    ///  change. false when it was not there or it failed, which is said in the log
    bool run_transition_function(const transition_function& function, const std::string_view when, const std::string_view scene_name, const std::string_view other_name);
    /// once a tick, before the scene is updated, while the scene plays: where the
    ///  pointer is over the game's UI, what the keys and a gamepad ask of it, what
    ///  happened to its buttons sent as events, and the click that was made
    void point_at_game_ui(driver_kernel* kernel, scene& active, double dt);
    /// what met, parted or broke in the scene since it was last asked, each as an event
    void raise_physics_events(scene& active);
    /// what the keys and a gamepad ask of the game's UI this frame: the project's own
    ///  actions where its input map has them, and the engine's keys where it has not
    gui::navigation read_ui_navigation(double dt);
    gui::navigation_repeat ui_repeat = {};
    ostd::vector<gui::button_change> ui_changes = {};

    void register_components();

    void handle_scene_load_event(const value& data);
    void handle_scene_asset_loaded_event(const value& data);
    void handle_scene_asset_unloaded_event(const value& data);
    void handle_scene_unload_event(const value& data);
    void handle_scene_info_event(const value& data);
    void handle_scene_playback_command_event(const value& data);

    void handle_ls_scenes_event(driver_kernel* kernel, const value& data);
  };

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_SCENE_SYSTEM_HPP