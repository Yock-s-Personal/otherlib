/**
 * \file services/editor_prefab_bindings.cpp
 * the editor's bindings about prefabs: what an object is to one, and what is done with
 * an instance
 **/
#include <format>
#include <string>
#include <string_view>

#include "core/profiler.hpp"

#include "scripting/main_thread_only.hpp"

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"
#include "services/prefab_edits.hpp"

namespace other {
  namespace bindings {
    namespace {

      constexpr std::string_view kNoEditor = "There is no editor to do it with.";

      std::string_view text_or_empty(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

    }  // namespace

    const char* native_editor_prefab_state(natural_t object, natural_t* out_top, uint32_t* out_flags) {
      PROFILE_SECTION("native_editor_prefab_state");
      *out_top = 0;
      *out_flags = 0;
      editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        return returned_string("");
      }
      const prefab_edits::instance_state state = prefab_edits::state_of(*editor, object);
      *out_top = state.top;
      *out_flags = static_cast<uint32_t>(state.what) | (state.readable ? 1u << 2 : 0u) | (state.same_shape ? 1u << 3 : 0u);
      /// the prefab's path on the first line, and a line for each thing that differs
      std::string text = state.prefab;
      for (const prefab_edits::difference& one : state.differs) {
        text += std::format("\n{}\t{}\t{}\t{}", one.object, one.component, one.field, one.added ? 1 : 0);
      }
      return returned_string(text);
    }

    const char* native_editor_prefab_make(natural_t object, const char* folder, nbool32* out_made) {
      PROFILE_SECTION("native_editor_prefab_make");
      *out_made = false;
      editor_services* editor = get_editor_services();
      if (editor == nullptr) {
        return returned_string(kNoEditor);
      }
      filepath file;
      const std::string refusal = prefab_edits::make(*editor, object, filepath{ text_or_empty(folder) }, &file);
      if (!refusal.empty()) {
        return returned_string(refusal);
      }
      *out_made = true;
      return returned_string(file.generic_string());
    }

    natural_t native_editor_prefab_place(const char* path, natural_t parent) {
      editor_services* editor = get_editor_services();
      return editor != nullptr ? prefab_edits::place(*editor, text_or_empty(path), parent) : 0;
    }

    const char* native_editor_prefab_put_back(natural_t object, const char* component, const char* field) {
      editor_services* editor = get_editor_services();
      return returned_string(editor != nullptr ? prefab_edits::put_back(*editor, object, text_or_empty(component), text_or_empty(field)) : std::string{ kNoEditor });
    }

    const char* native_editor_prefab_write(natural_t object, const char* component, const char* field) {
      editor_services* editor = get_editor_services();
      return returned_string(editor != nullptr ? prefab_edits::write_into_prefab(*editor, object, text_or_empty(component), text_or_empty(field)) : std::string{ kNoEditor });
    }

    void native_editor_prefab_cut_loose(natural_t object) {
      if (editor_services* editor = get_editor_services(); editor != nullptr) {
        prefab_edits::cut_loose(*editor, object);
      }
    }

  }  // namespace bindings
}  // namespace other
