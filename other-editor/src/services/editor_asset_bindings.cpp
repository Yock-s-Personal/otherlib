/**
 * \file services/editor_asset_bindings.cpp
 * the editor's bindings about a project's files as a window shows them: their pictures,
 * and handing one to the system
 **/
#include <string_view>

#include "services/editor_bindings.hpp"
#include "services/editor_services.hpp"
#include "services/system_shell.hpp"

namespace other {
  namespace bindings {

    natural_t native_editor_thumbnail(const char* file, int64_t modified, int32_t* out_width, int32_t* out_height, int32_t* out_state) {
      *out_width = 0;
      *out_height = 0;
      *out_state = static_cast<int32_t>(thumbnail_cache::state::FAILED);
      editor_services* editor = get_editor_services();
      if (editor == nullptr || file == nullptr || file[0] == '\0') {
        return 0;
      }

      const thumbnail_cache::picture made = editor->thumbnails.get(filepath{ file }, modified);
      *out_width = made.width;
      *out_height = made.height;
      *out_state = static_cast<int32_t>(made.made);
      return made.texture;
    }

    nbool32 native_editor_show_in_file_explorer(const char* path) {
      return path != nullptr && show_in_file_explorer(filepath{ path });
    }

    nbool32 native_editor_open_with_system(const char* path) {
      return path != nullptr && open_with_system(filepath{ path });
    }

  }  // namespace bindings
}  // namespace other
