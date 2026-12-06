/**
 * \file scripting/dotnet_bindings/asset_hold_bindings.cpp
 **/
#include "scripting/dotnet_bindings/asset_hold_bindings.hpp"

#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"

#include "asset/asset_handler.hpp"

namespace other {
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

  }  // namespace bindings
}  // namespace other
