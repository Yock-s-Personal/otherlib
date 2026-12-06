/**
 * \file scripting/dotnet_bindings/asset_hold_bindings.cpp
 **/
#include "scripting/dotnet_bindings/asset_hold_bindings.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "renderer/renderer_backend.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"

#include "asset/asset_handler.hpp"

namespace other {
  namespace detail {

    /// in component_bindings.cpp: what C# sends for a vertex and for a triangle
    ostd::vector<vertex> build_vertex_data(const float* vertex_data, int32_t vertex_count);
    ostd::vector<index> build_index_data(const int32_t* index_data, int32_t index_count);

  }  // namespace detail
  namespace bindings {
    namespace {

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      /// a file read for a script, kept until the script has taken its bytes
      std::string& read_file() {
        static std::string bytes;
        return bytes;
      }

    }  // namespace

    natural_t native_asset_hold_load(const char* path, int32_t kind) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_asset_hold_load");
      return script_assets::load(path != nullptr ? std::string_view{ path } : std::string_view{}, static_cast<asset::type>(kind));
    }

    nbool32 native_asset_hold_release(natural_t asset_id) {
      ASSERT_MAIN_THREAD();
      return script_assets::release(asset_id);
    }

    int32_t native_asset_hold_state(natural_t asset_id) {
      return static_cast<int32_t>(script_assets::state(asset_id));
    }

    const char* native_asset_hold_path(natural_t asset_id) {
      return returned_string(script_assets::path(asset_id));
    }

    nbool32 native_asset_hold_reload(natural_t asset_id) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_asset_hold_reload");
      asset_handler* assets = script_assets::handler();
      const asset* held = assets != nullptr && asset_id != 0 ? assets->get_loaded_asset(asset_id) : nullptr;
      /// what a script made has no file to be read again from
      if (held == nullptr || held->load_path.empty()) {
        return false;
      }
      /// through the asset system where there is one, as the 'asset' device's row goes: a
      ///  file the project's files reach is worked out again with what it reaches
      driver* host = detail::get_dotnet_native_driver_unchecked();
      if (host != nullptr && host->get_kernel().has_core_system<asset_system>()) {
        host->get_kernel().get_core_system<asset_system>().reload_asset(asset_id);
        return true;
      }
      assets->reload_asset(asset_id);
      return true;
    }

    int32_t native_assets_read_file(const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_assets_read_file");
      std::string& bytes = read_file();
      bytes.clear();
      const std::string_view asked = text_of(path);
      const asset_path found = find_asset_path(asked);
      if (!found.found()) {
        CORE_LOG_ERROR("No file was read for a script: the path '{}' {}", asked, found.problem.empty() ? std::string{ "leads nowhere" } : found.problem);
        return -1;
      }

      std::ifstream in{ found.resolved, std::ios::binary | std::ios::ate };
      const std::streamoff size = in.is_open() ? static_cast<std::streamoff>(in.tellg()) : -1;
      if (size < 0 || size > std::numeric_limits<int32_t>::max()) {
        CORE_LOG_ERROR("No file was read for a script: '{}' {}", asked, size < 0 ? "could not be opened" : "is too large to be given whole");
        return -1;
      }
      bytes.resize(static_cast<size_t>(size));
      in.seekg(0);
      in.read(bytes.data(), size);
      if (!in) {
        CORE_LOG_ERROR("No file was read for a script: '{}' could not be read to its end", asked);
        std::string{}.swap(bytes);
        return -1;
      }
      return static_cast<int32_t>(size);
    }

    void native_assets_take_file(uint8_t* out_bytes, const int32_t room) {
      ASSERT_MAIN_THREAD();
      std::string& bytes = read_file();
      if (out_bytes != nullptr && room > 0 && static_cast<size_t>(room) == bytes.size()) {
        std::memcpy(out_bytes, bytes.data(), bytes.size());
      }
      /// its memory goes with it: a data file may be large
      std::string{}.swap(bytes);
    }

    const char* native_assets_write_file(const char* path, const uint8_t* bytes, const int32_t size) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_assets_write_file");
      if (size < 0 || (bytes == nullptr && size > 0)) {
        return returned_string("No bytes were given to write.");
      }
      return returned_string(script_assets::write_file(text_of(path), std::span<const uint8_t>{ bytes, static_cast<size_t>(size) }));
    }

    nbool32 native_mesh_release(const char* name) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_mesh_release");
      asset_handler* assets = script_assets::handler();
      const std::string_view named = text_of(name);
      if (assets == nullptr || named.empty()) {
        return false;
      }
      /// a model's file is let go by what holds it
      const asset* made = assets->get_asset_by_virtual_path(filepath{ assets->memory_asset_path(asset::MODEL_SOURCE, named) });
      if (made == nullptr || made->asset_type != asset::MODEL_SOURCE || !made->load_path.empty()) {
        return false;
      }
      const natural_t id = made->id;
      const bool there = assets->asset_loaded(id) || (assets->asset_loading(id) && assets->get_asset_state(id) != asset_state::UNLOADING);
      if (!there) {
        return false;
      }
      assets->unload_asset(id);
      return true;
    }

    const char* native_mesh_path(const char* name) {
      const asset_handler* assets = script_assets::handler();
      const std::string_view named = text_of(name);
      return returned_string(assets != nullptr && !named.empty() ? assets->memory_asset_path(asset::MODEL_SOURCE, named) : std::string{});
    }

    natural_t native_mesh_apply(const char* name, const float* vertex_data, int32_t vertex_count, const int32_t* index_data, int32_t triangle_count, const int32_t* part_firsts, const char* part_materials, int32_t part_count) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_mesh_apply");
      const std::string named{ text_of(name) };
      asset_handler* assets = script_assets::handler();
      driver* host = detail::get_dotnet_native_driver_unchecked();
      if (assets == nullptr || subsystem<renderer_backend>::get() == nullptr || (host != nullptr && !host->rendering_enabled())) {
        CORE_LOG_WARN("Mesh '{}' is not made: nothing is drawn here, so there is no renderer to hold it.", named);
        return 0;
      }
      if (named.empty() || vertex_data == nullptr || index_data == nullptr || vertex_count <= 0 || triangle_count <= 0) {
        CORE_LOG_ERROR("Mesh '{}' is not made: it has {}.", named, named.empty() ? "no name" : "no triangles");
        return 0;
      }

      const ostd::vector<vertex> vertices = detail::build_vertex_data(vertex_data, vertex_count);
      const ostd::vector<index> indices = detail::build_index_data(index_data, triangle_count);

      /// a part runs to where the next begins, and the last to the end
      ostd::vector<mesh_part> parts;
      std::string_view materials = text_of(part_materials);
      for (int32_t part = 0; part_firsts != nullptr && part < part_count; ++part) {
        const size_t line = materials.find('\n');
        const std::string_view material = materials.substr(0, line);
        materials = line == std::string_view::npos ? std::string_view{} : materials.substr(line + 1);

        const int32_t first = std::clamp(part_firsts[part], 0, triangle_count);
        const int32_t next = part + 1 < part_count ? std::clamp(part_firsts[part + 1], first, triangle_count) : triangle_count;
        mesh_part& made = parts.emplace_back();
        made.first_triangle = static_cast<uint32_t>(first);
        made.triangle_count = static_cast<uint32_t>(next - first);
        if (!material.empty()) {
          made.material_asset = script_assets::of_path(material, asset::MATERIAL);
          if (made.material_asset == 0) {
            CORE_LOG_ERROR("Material '{}' of mesh '{}' could not begin loading: that part is drawn with none.", material, named);
          }
        }
      }
      return assets->add_model_source_asset(named, vertices, indices, parts);
    }

  }  // namespace bindings
}  // namespace other
