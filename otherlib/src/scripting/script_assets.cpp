/**
 * \file scripting/script_assets.cpp
 **/
#include "scripting/script_assets.hpp"

#include <filesystem>
#include <format>
#include <fstream>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "scripting/other_abi.hpp"

namespace other {
  namespace detail {
    namespace {

      asset_handler* assets_for_bindings = nullptr;

    }  // namespace

    void set_assets_for_bindings(asset_handler* handler) {
      assets_for_bindings = handler;
    }

  }  // namespace detail

  namespace script_assets {
    namespace {

      /// the asset as the handler has it, loaded or still loading
      const asset* known(asset_handler& assets, const natural_t asset_id) {
        if (const asset* loaded = assets.get_loaded_asset(asset_id); loaded != nullptr) {
          return loaded;
        }
        const asset_handler::pipeline_context* loading = assets.asset_loading(asset_id) ? assets.get_asset_pipeline_context(asset_id) : nullptr;
        return loading != nullptr ? &loading->loading_asset : nullptr;
      }

    }  // namespace

    asset_handler* handler() {
      if (detail::assets_for_bindings != nullptr) {
        return detail::assets_for_bindings;
      }
      driver* host = abi::oe_get_registry().get_driver();
      if (host == nullptr || !host->get_kernel().has_core_system<asset_system>()) {
        return nullptr;
      }
      return host->get_kernel().get_core_system<asset_system>().get_asset_manager().get();
    }

    bool is_script_kind(const asset::type kind) {
      switch (kind) {
        case asset::TEXTURE:
        case asset::MODEL_SOURCE:
        case asset::MATERIAL:
        case asset::AUDIO:
        case asset::ANIMATION:
        case asset::FONT:
        case asset::PREFAB:
        case asset::ANIMATION_GRAPH: return true;
        default: return false;
      }
    }

    natural_t load(const std::string_view path, const asset::type kind, std::string* why) {
      PROFILE_SECTION("script_assets::load");
      const auto refused = [why, path](std::string said) -> natural_t {
        CORE_LOG_ERROR("An asset was not loaded for a script: {}", said);
        if (why != nullptr) {
          *why = std::move(said);
        }
        return 0;
      };
      asset_handler* assets = handler();
      if (assets == nullptr) {
        return refused("there are no assets to ask here");
      }
      if (!is_script_kind(kind)) {
        return refused(std::format("'{}' was asked for as a kind no script loads", path));
      }
      const asset_path found = find_asset_path(path);
      if (!found.found()) {
        return refused(path.empty() ? std::string{ "no path was given" } : std::format("the path '{}' {}", path, found.problem.empty() ? std::string{ "leads nowhere" } : found.problem));
      }
      std::string said;
      const natural_t id = assets->hold_asset(found.resolved, kind, &said);
      return id != 0 ? id : refused(std::move(said));
    }

    bool release(const natural_t asset_id) {
      asset_handler* assets = handler();
      return assets != nullptr && assets->release_hold(asset_id);
    }

    asset_state state(const natural_t asset_id) {
      asset_handler* assets = handler();
      return assets != nullptr && asset_id != 0 ? assets->get_asset_state(asset_id) : asset_state::ERROR_STATE;
    }

    std::string path(const natural_t asset_id) {
      asset_handler* assets = handler();
      const asset* held = assets != nullptr ? known(*assets, asset_id) : nullptr;
      if (held == nullptr) {
        return "";
      }
      return held->absolute_path.empty() ? held->virtual_path.generic_string() : to_saved_asset_path(held->absolute_path);
    }

    asset::type kind(const natural_t asset_id) {
      asset_handler* assets = handler();
      const asset* held = assets != nullptr ? known(*assets, asset_id) : nullptr;
      return held != nullptr ? held->asset_type : asset::EMPTY;
    }

    bool fits(const natural_t asset_id, const asset::type field_kind, std::string* why) {
      /// with no assets to ask, nothing is known of the number, and it is taken
      if (asset_id == 0 || handler() == nullptr) {
        return true;
      }
      const asset::type is = kind(asset_id);
      if (is == field_kind) {
        return true;
      }
      if (why != nullptr) {
        *why = is == asset::EMPTY ? std::format("there is no asset {}: the field takes {}", asset_id, asset::kind_with_article(field_kind)) :
                                    std::format("the asset is {} and the field takes {}", asset::kind_with_article(is), asset::kind_with_article(field_kind));
      }
      return false;
    }

    natural_t of_path(const std::string_view path, const asset::type field_kind, std::string* why) {
      asset_handler* assets = handler();
      if (assets == nullptr || path.empty()) {
        return 0;
      }
      const auto refused = [why](std::string said) -> natural_t {
        CORE_LOG_ERROR("No asset was loaded for a path: {}", said);
        if (why != nullptr) {
          *why = std::move(said);
        }
        return 0;
      };
      /// made by a script: it has no file to find, and is held under the path itself
      if (const asset* made = assets->get_asset_by_virtual_path(filepath{ path }); made != nullptr && made->load_path.empty()) {
        if (field_kind != asset::EMPTY && made->asset_type != field_kind) {
          return refused(std::format("'{}' is {} and the field takes {}", path, asset::kind_with_article(made->asset_type), asset::kind_with_article(field_kind)));
        }
        return made->id;
      }

      const asset_path found = find_asset_path(path);
      if (!found.found()) {
        return refused(std::format("the path '{}' {}", path, found.problem.empty() ? std::string{ "leads nowhere" } : found.problem));
      }
      /// known before anything is loaded: a file of another kind is never begun
      if (const asset::type is = asset::get_type_of_file(found.resolved); field_kind != asset::EMPTY && is != field_kind) {
        return refused(std::format("'{}' is {} and the field takes {}", path, asset::kind_with_article(is), asset::kind_with_article(field_kind)));
      }
      return assets->load_asset(found.resolved);
    }

    filepath file_to_write(const std::string_view path, std::string& why) {
      const asset_path found = find_write_path(path);
      if (!found.found()) {
        why = std::format("The path '{}' {}.", path, found.problem);
        return {};
      }
      std::error_code failed;
      if (std::filesystem::is_directory(found.resolved, failed)) {
        why = std::format("'{}' is a folder.", found.resolved.generic_string());
        return {};
      }
      std::filesystem::create_directories(found.resolved.parent_path(), failed);
      if (failed) {
        why = std::format("The folder of '{}' could not be made: {}.", found.resolved.generic_string(), failed.message());
        return {};
      }
      return found.resolved;
    }

    std::string write_file(const std::string_view path, const std::span<const uint8_t> bytes) {
      PROFILE_SECTION("script_assets::write_file");
      std::string why;
      const filepath file = file_to_write(path, why);
      if (file.empty()) {
        return why;
      }
      std::ofstream out{ file, std::ios::binary | std::ios::trunc };
      out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      out.flush();
      if (!out) {
        return std::format("'{}' could not be written.", file.generic_string());
      }
      return {};
    }

  }  // namespace script_assets
}  // namespace other
