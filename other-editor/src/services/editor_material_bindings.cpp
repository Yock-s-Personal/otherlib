/**
 * \file services/editor_material_bindings.cpp
 * the editor's bindings about a material as a thing that is edited: the copy the editor
 * holds of one, and the picture of it
 **/
#include <cstring>
#include <string>
#include <string_view>

#include "core/profiler.hpp"

#include "scripting/dotnet_bindings/material_bindings.hpp"
#include "scripting/main_thread_only.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"

namespace other {
  namespace bindings {
    namespace {

      constexpr std::string_view kNoEditor = "There is no editor to change a material with.";

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      material_editor_service* materials() {
        editor_services* editor = get_editor_services();
        return editor != nullptr ? &editor->materials : nullptr;
      }

      /// what was last listed, kept so that each row is asked for by its place
      ostd::vector<material_editor_service::row>& listed_rows() {
        static ostd::vector<material_editor_service::row> rows;
        return rows;
      }
      ostd::vector<material_editor_service::slot>& listed_slots() {
        static ostd::vector<material_editor_service::slot> slots;
        return slots;
      }

    }  // namespace

    const char* native_editor_material_open(const char* file) {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->open(filepath{ text_or_empty(file) }) : std::string{ kNoEditor });
    }

    void native_editor_material_close() {
      if (material_editor_service* service = materials(); service != nullptr) {
        service->close();
      }
    }

    uint32_t native_editor_material_state(uint64_t* out_revision) {
      const material_editor_service* service = materials();
      *out_revision = service != nullptr ? service->revision() : 0;
      if (service == nullptr || !service->is_open()) {
        return 0;
      }
      return 1u | (service->dirty() ? 2u : 0u) | (service->changed_on_disk() ? 4u : 0u) | (service->can_undo() ? 8u : 0u) | (service->can_redo() ? 16u : 0u);
    }

    const char* native_editor_material_file() {
      const material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->file().generic_string() : std::string{});
    }

    const char* native_editor_material_name() {
      const material_editor_service* service = materials();
      return returned_string(service != nullptr ? std::string_view{ service->copy().name } : std::string_view{});
    }

    int32_t native_editor_material_row_count() {
      PROFILE_SECTION("bindings::native_editor_material_row_count");
      const material_editor_service* service = materials();
      listed_rows() = service != nullptr ? service->rows() : ostd::vector<material_editor_service::row>{};
      return static_cast<int32_t>(listed_rows().size());
    }

    const char* native_editor_material_row_at(int32_t index, int32_t* out_kind, uint32_t* out_flags, float* out_value, float* out_otherwise) {
      const auto& rows = listed_rows();
      if (index < 0 || static_cast<size_t>(index) >= rows.size()) {
        *out_kind = 0;
        *out_flags = 0;
        return returned_string({});
      }
      const material_editor_service::row& row = rows[index];
      *out_kind = static_cast<int32_t>(row.kind);
      *out_flags = (row.set ? 1u : 0u) | (row.in_layout ? 2u : 0u) | (row.in_surface ? 4u : 0u);
      material_value_floats(row.value, out_value);
      material_value_floats(row.otherwise, out_otherwise);
      return returned_string(row.name);
    }

    int32_t native_editor_material_slot_count() {
      const material_editor_service* service = materials();
      listed_slots() = service != nullptr ? service->slots() : ostd::vector<material_editor_service::slot>{};
      return static_cast<int32_t>(listed_slots().size());
    }

    const char* native_editor_material_slot_at(int32_t index, nbool32* out_in_layout) {
      const auto& slots = listed_slots();
      const bool there = index >= 0 && static_cast<size_t>(index) < slots.size();
      *out_in_layout = there && slots[index].in_layout;
      return returned_string(there ? std::string_view{ slots[index].name } : std::string_view{});
    }

    const char* native_editor_material_slot_path(int32_t index) {
      const auto& slots = listed_slots();
      return returned_string(index >= 0 && static_cast<size_t>(index) < slots.size() ? std::string_view{ slots[index].path } : std::string_view{});
    }

    const char* native_editor_material_set(const char* name, int32_t kind, const float* value) {
      material_editor_service* service = materials();
      if (service == nullptr) {
        return returned_string(kNoEditor);
      }
      const opt<material_value> given = material_value_of(kind, value);
      return returned_string(given.has_value() ? service->set_value(text_or_empty(name), *given) : std::string{ "That is no kind of value a material has." });
    }

    const char* native_editor_material_unset(const char* name) {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->unset_value(text_or_empty(name)) : std::string{ kNoEditor });
    }

    const char* native_editor_material_set_texture(const char* slot, const char* path) {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->set_texture(text_or_empty(slot), text_or_empty(path)) : std::string{ kNoEditor });
    }

    nbool32 native_editor_material_slot_in_surface(int32_t index) {
      const auto& slots = listed_slots();
      return index >= 0 && static_cast<size_t>(index) < slots.size() && slots[index].in_surface;
    }

    const char* native_editor_material_surface() {
      const material_editor_service* service = materials();
      return returned_string(service != nullptr && service->is_open() ? std::string_view{ service->copy().surface_path } : std::string_view{});
    }

    const char* native_editor_material_set_surface(const char* path) {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->set_surface(text_or_empty(path)) : std::string{ kNoEditor });
    }

    void native_editor_material_step_begin(const char* name) {
      if (material_editor_service* service = materials(); service != nullptr) {
        service->begin_step(text_or_empty(name));
      }
    }

    void native_editor_material_step_end() {
      if (material_editor_service* service = materials(); service != nullptr) {
        service->end_step();
      }
    }

    void native_editor_material_undo() {
      if (material_editor_service* service = materials(); service != nullptr) {
        service->undo();
      }
    }

    void native_editor_material_redo() {
      if (material_editor_service* service = materials(); service != nullptr) {
        service->redo();
      }
    }

    const char* native_editor_material_undo_name() {
      const material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->undo_name() : std::string_view{});
    }

    const char* native_editor_material_save() {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->save() : std::string{ kNoEditor });
    }

    nbool32 native_editor_material_check_disk() {
      material_editor_service* service = materials();
      return service != nullptr && service->check_disk();
    }

    const char* native_editor_material_reload() {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->reload() : std::string{ kNoEditor });
    }

    void native_editor_material_keep_copy() {
      if (material_editor_service* service = materials(); service != nullptr) {
        service->keep_copy();
      }
    }

    const char* native_editor_material_create(const char* file) {
      material_editor_service* service = materials();
      return returned_string(service != nullptr ? service->create(filepath{ text_or_empty(file) }) : std::string{ kNoEditor });
    }

    const char* native_editor_material_assign(const char* file, float x, float y) {
      editor_services* editor = get_editor_services();
      return returned_string(editor != nullptr ? editor->assign_material(text_or_empty(file), { x, y }) : std::string{ kNoEditor });
    }

    natural_t native_editor_material_preview(int32_t* out_width, int32_t* out_height, uint32_t* out_flags) {
      *out_width = 0;
      *out_height = 0;
      *out_flags = 0;
      editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        return 0;
      }
      material_preview_state& preview = editor->preview;
      /// asking is what has the picture drawn: one nobody asks for is not
      preview.asked = preview.frame;
      *out_flags = (preview.enabled ? 1u : 0u) | (preview.stale ? 2u : 0u);
      *out_width = preview.size.x;
      *out_height = preview.size.y;
      return preview.enabled ? preview.texture : 0;
    }

    void native_editor_material_preview_turn(float right, float up) {
      editor_services* editor = get_editor_services();
      if (editor == nullptr || (right == 0.f && up == 0.f)) {
        return;
      }
      editor->preview.yaw += right;
      editor->preview.pitch = glm::clamp(editor->preview.pitch + up, -85.f, 85.f);
      editor->preview.stale = true;
    }

    uint64_t native_editor_material_preview_draws() {
      const editor_services* editor = get_editor_services();
      return editor != nullptr ? editor->preview.draws : 0;
    }

  }  // namespace bindings
}  // namespace other
