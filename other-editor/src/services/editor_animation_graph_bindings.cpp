/**
 * \file services/editor_animation_graph_bindings.cpp
 * the editor's bindings about an animation graph as a thing that is edited: the copy the
 * editor holds of one, and where its nodes are drawn
 **/
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "core/profiler.hpp"

#include "scene/scene.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace bindings {
    namespace {

      constexpr std::string_view kNoEditor = "There is no editor to change an animation graph with.";

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      animation_graph_editor_service* graphs() {
        editor_services* editor = get_editor_services();
        return editor != nullptr ? &editor->animation_graphs : nullptr;
      }

      /// a place in a list as the service takes one: one below 0 is in no list
      size_t at(const int32_t index) {
        return index < 0 ? std::numeric_limits<size_t>::max() : static_cast<size_t>(index);
      }

      template <typename T>
      const T* listed(const ostd::vector<T>& list, const int32_t index) {
        return index >= 0 && static_cast<size_t>(index) < list.size() ? &list[index] : nullptr;
      }

      /// the selected object that runs the open graph in the game that plays, if one
      ///  does; and otherwise the copy played on its own in the preview, which is no object
      opt<animation_graph_editor_service::live_graph> live_now() {
        editor_services* editor = get_editor_services();
        const asset_handler* assets = script_assets::handler();
        if (editor == nullptr) {
          return std::nullopt;
        }
        if (assets != nullptr) {
          const opt<animation_graph_editor_service::live_graph> followed =
            editor->animation_graphs.live(editor->current_selection.scene_ptr, editor->current_selection.objects, [assets](const natural_t asset) -> opt<filepath> {
              return assets->get_local_asset_path(asset);
            });
          if (followed.has_value()) {
            return followed;
          }
        }
        graph_player* own = editor->animation_graphs.preview_player();
        if (own == nullptr) {
          return std::nullopt;
        }
        return animation_graph_editor_service::live_graph{ .object = 0, .player = own };
      }

      /// what a change answers: nothing when it was made, and otherwise why it was not
      template <typename Fn>
      const char* changed_by(Fn&& change) {
        animation_graph_editor_service* service = graphs();
        return returned_string(service != nullptr ? change(*service) : std::string{ kNoEditor });
      }

    }  // namespace

    const char* native_editor_animation_graph_open(const char* file) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.open(filepath{ text_or_empty(file) }); });
    }

    void native_editor_animation_graph_close() {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->close();
      }
    }

    uint32_t native_editor_animation_graph_state(uint64_t* out_revision) {
      const animation_graph_editor_service* service = graphs();
      *out_revision = service != nullptr ? service->revision() : 0;
      if (service == nullptr || !service->is_open()) {
        return 0;
      }
      return 1u | (service->dirty() ? 2u : 0u) | (service->changed_on_disk() ? 4u : 0u) | (service->can_undo() ? 8u : 0u) | (service->can_redo() ? 16u : 0u);
    }

    const char* native_editor_animation_graph_file() {
      const animation_graph_editor_service* service = graphs();
      return returned_string(service != nullptr ? service->file().generic_string() : std::string{});
    }

    const char* native_editor_animation_graph_name() {
      const animation_graph_editor_service* service = graphs();
      return returned_string(service != nullptr ? std::string_view{ service->copy().name } : std::string_view{});
    }

    const char* native_editor_animation_graph_problems() {
      PROFILE_SECTION("bindings::native_editor_animation_graph_problems");
      const animation_graph_editor_service* service = graphs();
      std::string lines;
      for (const std::string& problem : service != nullptr ? service->problems() : ostd::vector<std::string>{}) {
        lines += lines.empty() ? "" : "\n";
        lines += problem;
      }
      return returned_string(lines);
    }

    const char* native_editor_animation_graph_save() {
      return changed_by([](animation_graph_editor_service& service) -> std::string { return service.save(); });
    }

    nbool32 native_editor_animation_graph_check_disk() {
      animation_graph_editor_service* service = graphs();
      return service != nullptr && service->check_disk();
    }

    const char* native_editor_animation_graph_reload() {
      return changed_by([](animation_graph_editor_service& service) -> std::string { return service.reload(); });
    }

    void native_editor_animation_graph_keep_copy() {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->keep_copy();
      }
    }

    const char* native_editor_animation_graph_create(const char* file) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.create(filepath{ text_or_empty(file) }); });
    }

    void native_editor_animation_graph_undo() {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->undo();
      }
    }

    void native_editor_animation_graph_redo() {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->redo();
      }
    }

    const char* native_editor_animation_graph_undo_name() {
      const animation_graph_editor_service* service = graphs();
      return returned_string(service != nullptr ? service->undo_name() : std::string_view{});
    }

    void native_editor_animation_graph_step_begin(const char* name) {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->begin_step(text_or_empty(name));
      }
    }

    void native_editor_animation_graph_step_end() {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->end_step();
      }
    }

    int32_t native_editor_animation_graph_parameter_count() {
      const animation_graph_editor_service* service = graphs();
      return service != nullptr ? static_cast<int32_t>(service->copy().parameters.size()) : 0;
    }

    const char* native_editor_animation_graph_parameter_at(int32_t index, int32_t* out_kind, float* out_starts_at) {
      const animation_graph_editor_service* service = graphs();
      const graph_parameter* parameter = service != nullptr ? listed(service->copy().parameters, index) : nullptr;
      *out_kind = parameter != nullptr ? static_cast<int32_t>(parameter->kind) : 0;
      *out_starts_at = parameter != nullptr ? parameter->starts_at : 0.f;
      return returned_string(parameter != nullptr ? std::string_view{ parameter->name } : std::string_view{});
    }

    int32_t native_editor_animation_graph_state_count() {
      const animation_graph_editor_service* service = graphs();
      return service != nullptr ? static_cast<int32_t>(service->copy().states.size()) : 0;
    }

    const char* native_editor_animation_graph_state_at(int32_t index, float* out_speed, uint32_t* out_flags, int32_t* out_blend_clips) {
      const animation_graph_editor_service* service = graphs();
      const graph_state* state = service != nullptr ? listed(service->copy().states, index) : nullptr;
      *out_speed = state != nullptr ? state->speed : 1.f;
      *out_flags = state != nullptr ? (state->looping ? 1u : 0u) | (state->name == service->copy().entry ? 2u : 0u) : 0u;
      *out_blend_clips = state != nullptr ? static_cast<int32_t>(state->blend.size()) : 0;
      return returned_string(state != nullptr ? std::string_view{ state->name } : std::string_view{});
    }

    const char* native_editor_animation_graph_state_text(int32_t index, int32_t what) {
      const animation_graph_editor_service* service = graphs();
      const graph_state* state = service != nullptr ? listed(service->copy().states, index) : nullptr;
      if (state == nullptr) {
        return returned_string({});
      }
      switch (what) {
        case 0: return returned_string(state->clip.name);
        case 1: return returned_string(state->clip.path);
        case 2: return returned_string(state->blend_by);
        default: return returned_string({});
      }
    }

    const char* native_editor_animation_graph_blend_clip_at(int32_t state_index, int32_t index, float* out_at, nbool32 path) {
      const animation_graph_editor_service* service = graphs();
      const graph_state* state = service != nullptr ? listed(service->copy().states, state_index) : nullptr;
      const graph_blend_clip* blended = state != nullptr ? listed(state->blend, index) : nullptr;
      *out_at = blended != nullptr ? blended->at : 0.f;
      if (blended == nullptr) {
        return returned_string({});
      }
      return returned_string(path != 0 ? blended->clip.path : blended->clip.name);
    }

    int32_t native_editor_animation_graph_transition_count() {
      const animation_graph_editor_service* service = graphs();
      return service != nullptr ? static_cast<int32_t>(service->copy().transitions.size()) : 0;
    }

    const char* native_editor_animation_graph_transition_at(int32_t index, float* out_exit_time, float* out_length, int32_t* out_conditions, nbool32 to) {
      const animation_graph_editor_service* service = graphs();
      const graph_transition* transition = service != nullptr ? listed(service->copy().transitions, index) : nullptr;
      *out_exit_time = transition != nullptr ? transition->exit_time : 0.f;
      *out_length = transition != nullptr ? transition->length : 0.f;
      *out_conditions = transition != nullptr ? static_cast<int32_t>(transition->conditions.size()) : 0;
      if (transition == nullptr) {
        return returned_string({});
      }
      return returned_string(to != 0 ? transition->to : transition->from);
    }

    const char* native_editor_animation_graph_condition_at(int32_t transition_index, int32_t index, int32_t* out_how, float* out_value) {
      const animation_graph_editor_service* service = graphs();
      const graph_transition* transition = service != nullptr ? listed(service->copy().transitions, transition_index) : nullptr;
      const graph_condition* condition = transition != nullptr ? listed(transition->conditions, index) : nullptr;
      *out_how = condition != nullptr ? static_cast<int32_t>(condition->how) : 0;
      *out_value = condition != nullptr ? condition->value : 0.f;
      return returned_string(condition != nullptr ? std::string_view{ condition->parameter } : std::string_view{});
    }

    const char* native_editor_animation_graph_add_parameter(const char* name, int32_t kind) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string {
        if (kind < 0 || kind > graph_parameter::TRIGGER) {
          return "That is no kind of parameter.";
        }
        return service.add_parameter(text_or_empty(name), static_cast<graph_parameter::value_kind>(kind));
      });
    }

    const char* native_editor_animation_graph_remove_parameter(int32_t index) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.remove_parameter(at(index)); });
    }

    const char* native_editor_animation_graph_rename_parameter(int32_t index, const char* name) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.rename_parameter(at(index), text_or_empty(name)); });
    }

    const char* native_editor_animation_graph_set_parameter(int32_t index, int32_t kind, float starts_at) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string {
        if (kind < 0 || kind > graph_parameter::TRIGGER) {
          return "That is no kind of parameter.";
        }
        return service.set_parameter(at(index), static_cast<graph_parameter::value_kind>(kind), starts_at);
      });
    }

    const char* native_editor_animation_graph_add_state(const char* name, float x, float y, nbool32 placed) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string {
        return service.add_state(text_or_empty(name), placed != 0 ? opt<glm::vec2>{ glm::vec2{ x, y } } : std::nullopt);
      });
    }

    const char* native_editor_animation_graph_remove_state(int32_t index) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.remove_state(at(index)); });
    }

    const char* native_editor_animation_graph_rename_state(int32_t index, const char* name) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.rename_state(at(index), text_or_empty(name)); });
    }

    const char* native_editor_animation_graph_set_state(int32_t index, float speed, nbool32 looping) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.set_state(at(index), speed, looping != 0); });
    }

    const char* native_editor_animation_graph_set_clip(int32_t state, int32_t blend_clip, const char* name, const char* path) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.set_clip(at(state), blend_clip, text_or_empty(name), text_or_empty(path)); });
    }

    const char* native_editor_animation_graph_set_blend_by(int32_t state, const char* parameter) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.set_blend_by(at(state), text_or_empty(parameter)); });
    }

    const char* native_editor_animation_graph_add_blend_clip(int32_t state) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.add_blend_clip(at(state)); });
    }

    const char* native_editor_animation_graph_remove_blend_clip(int32_t state, int32_t index) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.remove_blend_clip(at(state), at(index)); });
    }

    const char* native_editor_animation_graph_set_blend_at(int32_t state, int32_t index, float blend_at) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.set_blend_at(at(state), at(index), blend_at); });
    }

    const char* native_editor_animation_graph_set_entry(int32_t state) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.set_entry(at(state)); });
    }

    const char* native_editor_animation_graph_add_transition(const char* from, const char* to) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.add_transition(text_or_empty(from), text_or_empty(to)); });
    }

    const char* native_editor_animation_graph_remove_transition(int32_t index) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.remove_transition(at(index)); });
    }

    const char* native_editor_animation_graph_remove_link(const char* from, const char* to) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.remove_link(text_or_empty(from), text_or_empty(to)); });
    }

    const char* native_editor_animation_graph_move_transition(int32_t index, int32_t by) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.move_transition(at(index), by); });
    }

    const char* native_editor_animation_graph_set_transition(int32_t index, float exit_time, float length) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.set_transition(at(index), exit_time, length); });
    }

    const char* native_editor_animation_graph_add_condition(int32_t transition) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.add_condition(at(transition)); });
    }

    const char* native_editor_animation_graph_remove_condition(int32_t transition, int32_t index) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string { return service.remove_condition(at(transition), at(index)); });
    }

    const char* native_editor_animation_graph_set_condition(int32_t transition, int32_t index, const char* parameter, int32_t how, float value) {
      return changed_by([&](animation_graph_editor_service& service) -> std::string {
        if (how < 0 || how > graph_condition::TRIGGERED) {
          return "That is no way to compare.";
        }
        return service.set_condition(at(transition), at(index), text_or_empty(parameter), static_cast<graph_condition::compare>(how), value);
      });
    }

    nbool32 native_editor_animation_graph_place(const char* node, float* out_position) {
      const animation_graph_editor_service* service = graphs();
      const glm::vec2* place = service != nullptr ? service->place_of(text_or_empty(node)) : nullptr;
      out_position[0] = place != nullptr ? place->x : 0.f;
      out_position[1] = place != nullptr ? place->y : 0.f;
      return place != nullptr;
    }

    void native_editor_animation_graph_places_begin() {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->begin_places();
      }
    }

    void native_editor_animation_graph_place_set(const char* node, float x, float y) {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->set_place(text_or_empty(node), { x, y });
      }
    }

    void native_editor_animation_graph_places_end(const char* step, nbool32 recorded) {
      if (animation_graph_editor_service* service = graphs(); service != nullptr) {
        service->end_places(text_or_empty(step), recorded != 0);
      }
    }

    nbool32 native_editor_animation_graph_live(float* out_phase, float* out_faded) {
      const opt<animation_graph_editor_service::live_graph> live = live_now();
      out_phase[0] = live.has_value() ? live->player->phase() : 0.f;
      out_faded[0] = live.has_value() ? live->player->faded() : 0.f;
      return live.has_value();
    }

    const char* native_editor_animation_graph_live_text(int32_t which) {
      const opt<animation_graph_editor_service::live_graph> live = live_now();
      if (!live.has_value()) {
        return returned_string(std::string_view{});
      }
      const graph_player& player = *live->player;
      const auto state_name = [&player](const int32_t state) -> std::string_view {
        return state >= 0 ? std::string_view{ player.graph()->states[state].name } : std::string_view{};
      };
      switch (which) {
        case 0: return returned_string(state_name(player.state()));
        case 1: return returned_string(state_name(player.entering()));
        case 2: return returned_string(live->object != 0 ? std::string_view{ get_editor_services()->current_selection.scene_ptr->get_object(live->object).name } : std::string_view{});
        default: return returned_string(std::string_view{});
      }
    }

    nbool32 native_editor_animation_graph_live_value(const char* parameter, float* out_value) {
      const opt<animation_graph_editor_service::live_graph> live = live_now();
      const opt<float> value = live.has_value() ? live->player->value(text_or_empty(parameter)) : std::nullopt;
      out_value[0] = value.value_or(0.f);
      return value.has_value();
    }

    nbool32 native_editor_animation_graph_live_set(const char* parameter, float value) {
      const opt<animation_graph_editor_service::live_graph> live = live_now();
      if (!live.has_value() || !live->player->set(text_or_empty(parameter), value)) {
        return false;
      }
      /// a preview that is held shows it at once
      get_editor_services()->graph_preview.stale = true;
      return true;
    }

    natural_t native_editor_animation_graph_preview(int32_t* out_width, int32_t* out_height, uint32_t* out_flags) {
      editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        *out_flags = 0;
        *out_width = 0;
        *out_height = 0;
        return 0;
      }
      graph_preview_state& preview = editor->graph_preview;
      preview.asked = preview.frame;
      *out_flags = (preview.enabled ? 1u : 0u) | (editor->animation_graphs.preview_playing() ? 2u : 0u) | (preview.followed ? 4u : 0u);
      *out_width = preview.size.x;
      *out_height = preview.size.y;
      return preview.enabled ? preview.texture : 0;
    }

    void native_editor_animation_graph_preview_turn(float right, float up) {
      if (editor_services* editor = get_editor_services(); editor != nullptr) {
        editor->graph_preview.yaw += right;
        editor->graph_preview.pitch = glm::clamp(editor->graph_preview.pitch + up, -85.f, 85.f);
        editor->graph_preview.stale = true;
      }
    }

    uint64_t native_editor_animation_graph_preview_draws() {
      const editor_services* editor = get_editor_services();
      return editor != nullptr ? editor->graph_preview.draws : 0;
    }

    void native_editor_animation_graph_preview_command(int32_t command) {
      editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        return;
      }
      switch (command) {
        case 0: editor->animation_graphs.preview_play(); break;
        case 1: editor->animation_graphs.preview_pause(); break;
        case 2: editor->animation_graphs.preview_restart(); break;
        default: break;
      }
      editor->graph_preview.stale = true;
    }

    const char* native_editor_animation_graph_preview_text(int32_t which) {
      const editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        return returned_string(std::string_view{});
      }
      return returned_string(which == 0 ? std::string_view{ editor->graph_preview.says } : std::string_view{ editor->animation_graphs.preview_model() });
    }

    void native_editor_animation_graph_preview_set_model(const char* model) {
      if (editor_services* editor = get_editor_services(); editor != nullptr) {
        editor->animation_graphs.set_preview_model(text_or_empty(model));
        editor->graph_preview.stale = true;
      }
    }

  }  // namespace bindings
}  // namespace other
