/**
 * \file services/editor_surface_graph_bindings.cpp
 * the editor's bindings about a surface graph as a thing that is edited: the copy the
 * editor holds of one, its nodes and what is joined, and the kinds of node there are
 **/
#include <cstdint>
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

      constexpr std::string_view kNoEditor = "There is no editor to change a surface graph with.";

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      surface_graph_editor_service* graphs() {
        editor_services* editor = get_editor_services();
        return editor != nullptr ? &editor->surface_graphs : nullptr;
      }

      const surface_graph_node* node_of(const uint64_t id) {
        const surface_graph_editor_service* service = graphs();
        return service != nullptr && service->is_open() ? service->copy().find(static_cast<natural_t>(id)) : nullptr;
      }

      /// what a change answers: nothing when it was made, and otherwise why it was not
      template <typename Fn>
      const char* changed_by(Fn&& change) {
        surface_graph_editor_service* service = graphs();
        return returned_string(service != nullptr ? change(*service) : std::string{ kNoEditor });
      }

      /// a place in a list as the service takes one: one below 0 is in no list
      uint8_t at(const int32_t index) {
        return index < 0 || index > 254 ? uint8_t{ 255 } : static_cast<uint8_t>(index);
      }

      void give(float* out, const glm::vec4& value) {
        for (glm::length_t i = 0; i < 4; ++i) {
          out[i] = value[i];
        }
      }

    }  // namespace

    const char* native_editor_surface_graph_open(const char* file) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string { return service.open(filepath{ text_or_empty(file) }); });
    }

    void native_editor_surface_graph_close() {
      if (surface_graph_editor_service* service = graphs(); service != nullptr) {
        service->close();
      }
    }

    uint32_t native_editor_surface_graph_state(uint64_t* out_revision) {
      const surface_graph_editor_service* service = graphs();
      *out_revision = service != nullptr ? service->revision() : 0;
      if (service == nullptr || !service->is_open()) {
        return 0;
      }
      return 1u | (service->dirty() ? 2u : 0u) | (service->changed_on_disk() ? 4u : 0u) | (service->can_undo() ? 8u : 0u) | (service->can_redo() ? 16u : 0u);
    }

    const char* native_editor_surface_graph_text(int32_t what) {
      PROFILE_SECTION("bindings::native_editor_surface_graph_text");
      const surface_graph_editor_service* service = graphs();
      if (service == nullptr || !service->is_open()) {
        return returned_string(std::string_view{});
      }
      switch (what) {
        case 0: return returned_string(service->file().generic_string());
        case 1: return returned_string(std::string_view{ service->copy().name });
        case 2: return returned_string(service->text());
        case 3: {
          std::string lines;
          for (const surface_graph_problem& problem : service->problems()) {
            lines += std::format("{}{}\t{}", lines.empty() ? "" : "\n", problem.node, problem.text);
          }
          return returned_string(lines);
        } break;

        case 4: return returned_string(service->undo_name());
        case 5: return returned_string(service->surface_file().generic_string());
        default: return returned_string(std::string_view{});
      }
    }

    const char* native_editor_surface_graph_save() {
      return changed_by([](surface_graph_editor_service& service) -> std::string { return service.save(); });
    }

    nbool32 native_editor_surface_graph_check_disk() {
      surface_graph_editor_service* service = graphs();
      return service != nullptr && service->check_disk();
    }

    const char* native_editor_surface_graph_reload() {
      return changed_by([](surface_graph_editor_service& service) -> std::string { return service.reload(); });
    }

    void native_editor_surface_graph_keep_copy() {
      if (surface_graph_editor_service* service = graphs(); service != nullptr) {
        service->keep_copy();
      }
    }

    const char* native_editor_surface_graph_create(const char* file) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string { return service.create(filepath{ text_or_empty(file) }); });
    }

    void native_editor_surface_graph_undo() {
      if (surface_graph_editor_service* service = graphs(); service != nullptr) {
        service->undo();
      }
    }

    void native_editor_surface_graph_redo() {
      if (surface_graph_editor_service* service = graphs(); service != nullptr) {
        service->redo();
      }
    }

    void native_editor_surface_graph_step_begin(const char* name) {
      if (surface_graph_editor_service* service = graphs(); service != nullptr) {
        service->begin_step(text_or_empty(name));
      }
    }

    void native_editor_surface_graph_step_end() {
      if (surface_graph_editor_service* service = graphs(); service != nullptr) {
        service->end_step();
      }
    }

    int32_t native_editor_surface_graph_kind_count() {
      return static_cast<int32_t>(surface_node_kinds().size());
    }

    const char* native_editor_surface_graph_kind_at(int32_t index, int32_t what, uint32_t* out_flags) {
      const ostd::vector<surface_node_kind>& kinds = surface_node_kinds();
      *out_flags = 0;
      if (index < 0 || static_cast<size_t>(index) >= kinds.size()) {
        return returned_string(std::string_view{});
      }
      const surface_node_kind& kind = kinds[index];
      *out_flags = static_cast<uint32_t>(kind.flags) | (static_cast<uint32_t>(kind.least_size) << 8) | (static_cast<uint32_t>(kind.most_size) << 16) | (static_cast<uint32_t>(kind.width) << 24);
      return returned_string(what == 0 ? kind.word : what == 1 ? kind.title :
                                                                 kind.group);
    }

    int32_t native_editor_surface_graph_node_count() {
      const surface_graph_editor_service* service = graphs();
      return service != nullptr && service->is_open() ? static_cast<int32_t>(service->copy().nodes.size()) : 0;
    }

    uint64_t native_editor_surface_graph_node_at(int32_t index, int32_t* out_kind, float* out_place, float* out_value, int32_t* out_size, int32_t* out_inputs, int32_t* out_outputs) {
      const surface_graph_editor_service* service = graphs();
      *out_kind = 0;
      *out_size = 0;
      *out_inputs = 0;
      *out_outputs = 0;
      if (service == nullptr || !service->is_open() || index < 0 || static_cast<size_t>(index) >= service->copy().nodes.size()) {
        return 0;
      }
      const surface_graph_node& node = service->copy().nodes[index];
      const surface_node_kind& kind = surface_node_kinds()[node.kind];
      *out_kind = static_cast<int32_t>(node.kind);
      out_place[0] = node.at.x;
      out_place[1] = node.at.y;
      give(out_value, node.value);
      *out_size = node.size;
      *out_inputs = static_cast<int32_t>(kind.inputs.size());
      *out_outputs = static_cast<int32_t>(kind.outputs.size());
      return node.id;
    }

    const char* native_editor_surface_graph_node_text(uint64_t id, int32_t what) {
      const surface_graph_node* node = node_of(id);
      return returned_string(node == nullptr ? std::string_view{} : what == 0 ? std::string_view{ node->name } :
                                                                                std::string_view{ node->code });
    }

    const char* native_editor_surface_graph_input_at(uint64_t id, int32_t input, uint64_t* out_from, int32_t* out_output, float* out_value, int32_t* out_width, uint32_t* out_flags) {
      const surface_graph_node* node = node_of(id);
      *out_from = 0;
      *out_output = 0;
      *out_width = 0;
      *out_flags = 0;
      if (node == nullptr || input < 0 || static_cast<size_t>(input) >= node->inputs.size()) {
        return returned_string(std::string_view{});
      }
      const surface_node_kind& kind = surface_node_kinds()[node->kind];
      const surface_graph_pin& pin = kind.inputs[input];
      const surface_graph_input& given_to = node->inputs[input];
      *out_from = given_to.from;
      *out_output = given_to.output;
      give(out_value, given_to.value);
      /// what is typed for it while nothing is joined: one number for one that takes any
      *out_width = pin.width == 0 ? 1 : pin.width;
      /// 1: it has a value to type while nothing is joined. an end's is left as the
      ///  material makes it, and some are the point's own (its uv, its normal)
      *out_flags = !kind.is(kNodeFixed) && pin.unsaid_is.empty() ? 1u : 0u;
      return returned_string(pin.name);
    }

    const char* native_editor_surface_graph_output_at(uint64_t id, int32_t output, int32_t* out_width) {
      const surface_graph_editor_service* service = graphs();
      const surface_graph_node* node = node_of(id);
      *out_width = 0;
      if (node == nullptr || output < 0 || static_cast<size_t>(output) >= surface_node_kinds()[node->kind].outputs.size()) {
        return returned_string(std::string_view{});
      }
      *out_width = surface_graph_width(service->copy(), node->id, static_cast<uint8_t>(output));
      return returned_string(surface_node_kinds()[node->kind].outputs[output].name);
    }

    const char* native_editor_surface_graph_add_node(const char* kind, float x, float y, uint64_t* out_id) {
      *out_id = 0;
      return changed_by([&](surface_graph_editor_service& service) -> std::string {
        natural_t made = 0;
        std::string refusal = service.add_node(text_or_empty(kind), { x, y }, &made);
        *out_id = made;
        return refusal;
      });
    }

    const char* native_editor_surface_graph_remove_node(uint64_t id) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string { return service.remove_node(static_cast<natural_t>(id)); });
    }

    const char* native_editor_surface_graph_link(uint64_t from, int32_t output, uint64_t to, int32_t input) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string {
        return service.link(static_cast<natural_t>(from), at(output), static_cast<natural_t>(to), at(input));
      });
    }

    const char* native_editor_surface_graph_unlink(uint64_t to, int32_t input) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string { return service.unlink(static_cast<natural_t>(to), at(input)); });
    }

    const char* native_editor_surface_graph_set_text(uint64_t id, int32_t what, const char* text) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string {
        return what == 0 ? service.set_name(static_cast<natural_t>(id), text_or_empty(text)) : service.set_code(static_cast<natural_t>(id), text_or_empty(text));
      });
    }

    const char* native_editor_surface_graph_set_value(uint64_t id, int32_t input, float x, float y, float z, float w) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string {
        return input < 0 ? service.set_value(static_cast<natural_t>(id), { x, y, z, w }) : service.set_input_value(static_cast<natural_t>(id), at(input), { x, y, z, w });
      });
    }

    const char* native_editor_surface_graph_set_size(uint64_t id, int32_t size) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string { return service.set_size(static_cast<natural_t>(id), at(size)); });
    }

    const char* native_editor_surface_graph_move(uint64_t id, float x, float y) {
      return changed_by([&](surface_graph_editor_service& service) -> std::string { return service.move_node(static_cast<natural_t>(id), { x, y }); });
    }

  }  // namespace bindings
}  // namespace other
