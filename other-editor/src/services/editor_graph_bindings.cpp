/**
 * \file services/editor_graph_bindings.cpp
 * the editor's bindings about the project's scene graph as a thing that is edited
 **/
#include <algorithm>
#include <format>
#include <string>
#include <string_view>

#include "core/profiler.hpp"

#include "scripting/main_thread_only.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      scene_graph_service* graph_service() {
        editor_services* editor = get_editor_services();
        return editor != nullptr ? &editor->scene_graph : nullptr;
      }

      function_list_place place_of(const char* scene, const char* leads_to, nbool32 on_enter) {
        return { .scene = std::string{ text_or_empty(scene) }, .leads_to = std::string{ text_or_empty(leads_to) }, .on_enter = on_enter != 0 };
      }

      opt<transition_function> function_of(int32_t language, const char* name) {
        if (language < 0 || language > static_cast<int32_t>(transition_function::language::OCMD)) {
          return std::nullopt;
        }
        return transition_function{ .written_in = static_cast<transition_function::language>(language), .name = std::string{ text_or_empty(name) } };
      }

      /// "Add" for a list on the way out of a scene reads "Add Exit Function"
      std::string step_name(const std::string_view what, const function_list_place& place) {
        return std::format("{} {} Function", what, place.on_enter ? "Enter" : "Exit");
      }

      const char* applied(const std::string_view step, const scene_graph_edit& edited) {
        scene_graph_service* service = graph_service();
        return returned_string(service != nullptr ? service->apply(step, edited) : std::string{ "There is no editor to change the graph with." });
      }

    }  // namespace

    uint64_t native_editor_graph_revision() {
      const scene_graph_service* service = graph_service();
      return service != nullptr ? service->revision() : 0;
    }

    nbool32 native_editor_graph_has_project() {
      const scene_graph_service* service = graph_service();
      return service != nullptr && service->has_project();
    }

    int32_t native_editor_graph_scene_count() {
      const scene_graph_service* service = graph_service();
      return service != nullptr ? static_cast<int32_t>(service->graph().scenes.size()) : 0;
    }

    const char* native_editor_graph_scene_at(int32_t index, uint32_t* out_flags, int32_t* out_state) {
      *out_flags = 0;
      *out_state = static_cast<int32_t>(scene_load_state::UNKNOWN);
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->graph().scenes.size()) {
        return returned_string({});
      }

      const project_scene_row& row = service->graph().scenes[index];
      const scene_graph_service::scene_standing standing = service->standing_of ? service->standing_of(row.name) : scene_graph_service::scene_standing{};
      *out_flags = (service->graph().starting_scene == row.name ? 1u : 0u) | (standing.active ? 2u : 0u);
      *out_state = static_cast<int32_t>(standing.loaded);
      return returned_string(row.name);
    }

    const char* native_editor_graph_scene_path(int32_t index) {
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->graph().scenes.size()) {
        return returned_string({});
      }
      return returned_string(service->graph().scenes[index].path);
    }

    int32_t native_editor_graph_transition_count() {
      const scene_graph_service* service = graph_service();
      return service != nullptr ? static_cast<int32_t>(service->graph().transitions.size()) : 0;
    }

    nbool32 native_editor_graph_transition_at(int32_t index, int32_t* out_from, int32_t* out_to, nbool32* out_when_asked) {
      *out_from = -1;
      *out_to = -1;
      *out_when_asked = false;
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->graph().transitions.size()) {
        return false;
      }

      const scene_graph_description& graph = service->graph();
      const scene_transition& edge = graph.transitions[index];
      const auto from = std::ranges::find(graph.scenes, edge.from, &project_scene_row::name);
      const auto to = std::ranges::find(graph.scenes, edge.to, &project_scene_row::name);
      if (from == graph.scenes.end() || to == graph.scenes.end()) {
        return false;
      }
      *out_from = static_cast<int32_t>(from - graph.scenes.begin());
      *out_to = static_cast<int32_t>(to - graph.scenes.begin());
      *out_when_asked = edge.load_when_asked;
      return true;
    }

    int32_t native_editor_graph_function_count(const char* scene, const char* leads_to, nbool32 on_enter) {
      const scene_graph_service* service = graph_service();
      const ostd::vector<transition_function>* list = service != nullptr ? function_list(service->graph(), place_of(scene, leads_to, on_enter)) : nullptr;
      return list != nullptr ? static_cast<int32_t>(list->size()) : 0;
    }

    const char* native_editor_graph_function_at(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index, int32_t* out_language, nbool32* out_there) {
      *out_language = 0;
      *out_there = false;
      const scene_graph_service* service = graph_service();
      const ostd::vector<transition_function>* list = service != nullptr ? function_list(service->graph(), place_of(scene, leads_to, on_enter)) : nullptr;
      if (list == nullptr || index < 0 || static_cast<size_t>(index) >= list->size()) {
        return returned_string({});
      }

      /// a copy: asking whether it is there may call into a script, which may ask in turn
      const transition_function function = (*list)[index];
      *out_language = static_cast<int32_t>(function.written_in);
      *out_there = service->has_function && service->has_function(function);
      return returned_string(function.name);
    }

    int32_t native_editor_graph_problem_count() {
      const scene_graph_service* service = graph_service();
      return service != nullptr ? static_cast<int32_t>(service->problems().size()) : 0;
    }

    const char* native_editor_graph_problem_at(int32_t index) {
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->problems().size()) {
        return returned_string({});
      }
      return returned_string(service->problems()[index]);
    }

    int32_t native_editor_graph_handler_count() {
      scene_graph_service* service = graph_service();
      if (service == nullptr) {
        return 0;
      }
      service->listed_handlers.clear();
      if (service->list_handlers) {
        service->list_handlers(service->listed_handlers);
      }
      return static_cast<int32_t>(service->listed_handlers.size());
    }

    const char* native_editor_graph_handler_at(int32_t index, nbool32* out_on_enter) {
      *out_on_enter = false;
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->listed_handlers.size()) {
        return returned_string({});
      }
      *out_on_enter = service->listed_handlers[index].on_enter;
      return returned_string(service->listed_handlers[index].scene);
    }

    const char* native_editor_graph_handler_other(int32_t index) {
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->listed_handlers.size()) {
        return returned_string({});
      }
      return returned_string(service->listed_handlers[index].other);
    }

    int32_t native_editor_graph_known_function_count(int32_t language) {
      scene_graph_service* service = graph_service();
      if (service == nullptr) {
        return 0;
      }
      service->listed_functions.clear();
      if (service->list_functions && language >= 0 && language <= static_cast<int32_t>(transition_function::language::OCMD)) {
        service->list_functions(static_cast<transition_function::language>(language), service->listed_functions);
      }
      return static_cast<int32_t>(service->listed_functions.size());
    }

    const char* native_editor_graph_known_function_at(int32_t index) {
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || static_cast<size_t>(index) >= service->listed_functions.size()) {
        return returned_string({});
      }
      return returned_string(service->listed_functions[index]);
    }

    nbool32 native_editor_graph_has_function(int32_t language, const char* name) {
      const scene_graph_service* service = graph_service();
      const opt<transition_function> function = function_of(language, name);
      return service != nullptr && function.has_value() && service->has_function && service->has_function(*function);
    }

    void native_editor_graph_step_begin(const char* step) {
      if (scene_graph_service* service = graph_service(); service != nullptr) {
        service->begin_step(text_or_empty(step));
      }
    }

    const char* native_editor_graph_step_end() {
      scene_graph_service* service = graph_service();
      return returned_string(service != nullptr ? service->end_step() : std::string{});
    }

    const char* native_editor_graph_add_transition(const char* from, const char* to) {
      PROFILE_SECTION("bindings::native_editor_graph_add_transition");
      const scene_graph_service* service = graph_service();
      return service == nullptr ? returned_string({}) : applied("Add Transition", add_transition(service->graph(), text_or_empty(from), text_or_empty(to)));
    }

    const char* native_editor_graph_remove_transition(const char* from, const char* to) {
      const scene_graph_service* service = graph_service();
      return service == nullptr ? returned_string({}) : applied("Remove Transition", remove_transition(service->graph(), text_or_empty(from), text_or_empty(to)));
    }

    const char* native_editor_graph_set_when_asked(const char* from, const char* to, nbool32 when_asked) {
      const scene_graph_service* service = graph_service();
      return service == nullptr ? returned_string({}) : applied("Change When a Scene Loads", set_load_when_asked(service->graph(), text_or_empty(from), text_or_empty(to), when_asked != 0));
    }

    const char* native_editor_graph_set_starting(const char* name) {
      const scene_graph_service* service = graph_service();
      return service == nullptr ? returned_string({}) : applied("Change the Starting Scene", set_starting_scene(service->graph(), text_or_empty(name)));
    }

    const char* native_editor_graph_rename_scene(const char* name, const char* new_name) {
      PROFILE_SECTION("bindings::native_editor_graph_rename_scene");
      scene_graph_service* service = graph_service();
      return returned_string(service != nullptr ? service->rename_scene(text_or_empty(name), text_or_empty(new_name)) : std::string{});
    }

    const char* native_editor_graph_add_scene(const char* name, const char* file) {
      PROFILE_SECTION("bindings::native_editor_graph_add_scene");
      scene_graph_service* service = graph_service();
      return returned_string(service != nullptr ? service->add_scene(text_or_empty(name), filepath{ text_or_empty(file) }) : std::string{});
    }

    const char* native_editor_graph_add_new_scene(const char* name) {
      PROFILE_SECTION("bindings::native_editor_graph_add_new_scene");
      scene_graph_service* service = graph_service();
      return returned_string(service != nullptr ? service->add_new_scene(text_or_empty(name)) : std::string{});
    }

    const char* native_editor_graph_remove_scene(const char* name) {
      PROFILE_SECTION("bindings::native_editor_graph_remove_scene");
      scene_graph_service* service = graph_service();
      return returned_string(service != nullptr ? service->remove_scene(text_or_empty(name)) : std::string{});
    }

    const char* native_editor_graph_new_scene_file(const char* name) {
      const scene_graph_service* service = graph_service();
      return returned_string(service != nullptr && service->has_project() ? service->new_scene_file(text_or_empty(name)).generic_string() : std::string{});
    }

    const char* native_editor_graph_add_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t language, const char* name) {
      const scene_graph_service* service = graph_service();
      const opt<transition_function> function = function_of(language, name);
      if (service == nullptr || !function.has_value()) {
        return returned_string(service == nullptr ? "" : "That is not a language a transition's function is written in.");
      }
      const function_list_place place = place_of(scene, leads_to, on_enter);
      return applied(step_name("Add", place), add_function(service->graph(), place, *function));
    }

    const char* native_editor_graph_remove_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index) {
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0) {
        return returned_string(service == nullptr ? "" : "That list has no such function.");
      }
      const function_list_place place = place_of(scene, leads_to, on_enter);
      return applied(step_name("Remove", place), remove_function(service->graph(), place, static_cast<size_t>(index)));
    }

    const char* native_editor_graph_move_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index, int32_t to) {
      const scene_graph_service* service = graph_service();
      if (service == nullptr || index < 0 || to < 0) {
        return returned_string(service == nullptr ? "" : "That list has no such place.");
      }
      const function_list_place place = place_of(scene, leads_to, on_enter);
      return applied(step_name("Move", place), move_function(service->graph(), place, static_cast<size_t>(index), static_cast<size_t>(to)));
    }

    const char* native_editor_graph_set_function(const char* scene, const char* leads_to, nbool32 on_enter, int32_t index, int32_t language, const char* name) {
      const scene_graph_service* service = graph_service();
      const opt<transition_function> function = function_of(language, name);
      if (service == nullptr || !function.has_value() || index < 0) {
        return returned_string(service == nullptr ? "" : "That list has no such function.");
      }
      const function_list_place place = place_of(scene, leads_to, on_enter);
      return applied(step_name("Change", place), set_function(service->graph(), place, static_cast<size_t>(index), *function));
    }

    nbool32 native_editor_graph_can_undo() {
      const scene_graph_service* service = graph_service();
      return service != nullptr && service->can_undo();
    }

    nbool32 native_editor_graph_can_redo() {
      const scene_graph_service* service = graph_service();
      return service != nullptr && service->can_redo();
    }

    void native_editor_graph_undo() {
      if (scene_graph_service* service = graph_service(); service != nullptr) {
        service->undo();
      }
    }

    void native_editor_graph_redo() {
      if (scene_graph_service* service = graph_service(); service != nullptr) {
        service->redo();
      }
    }

    const char* native_editor_graph_undo_name() {
      const scene_graph_service* service = graph_service();
      return returned_string(service != nullptr ? service->undo_name() : std::string_view{});
    }

    nbool32 native_editor_graph_place(const char* name, float* out_position) {
      const scene_graph_service* service = graph_service();
      const glm::vec2* place = service != nullptr ? service->layout().place_of(text_or_empty(name)) : nullptr;
      if (place == nullptr) {
        return false;
      }
      out_position[0] = place->x;
      out_position[1] = place->y;
      return true;
    }

    void native_editor_graph_places_begin() {
      if (scene_graph_service* service = graph_service(); service != nullptr) {
        service->begin_places();
      }
    }

    void native_editor_graph_place_set(const char* name, float x, float y) {
      if (scene_graph_service* service = graph_service(); service != nullptr) {
        service->place(text_or_empty(name), { x, y });
      }
    }

    void native_editor_graph_places_end(const char* step, nbool32 recorded) {
      if (scene_graph_service* service = graph_service(); service != nullptr) {
        service->end_places(text_or_empty(step), recorded != 0);
      }
    }

  }  // namespace bindings
}  // namespace other
