/**
 * \file asset/asset.cpp
 **/
#include "asset/asset.hpp"

#include <filesystem>
#include <mutex>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "data-structures/std_container.hpp"
#include "file/path_helpers.hpp"

namespace other {

  domain_hit classify(const manifest_domain& d, const filepath& abs) {
    const opt<std::string> rel = try_relative(abs, d.root_abs);
    if (!rel.has_value()) {
      return domain_hit::OUTSIDE;
    }

    if (d.set.matches(*rel)) {
      return domain_hit::INSIDE;
    }

    if (d.set.excluded(*rel)) {
      return domain_hit::EXCLUDED;
    }

    return domain_hit::OUTSIDE;
  }

  asset::type asset::get_type_from_extension(const std::string_view extension) {
    for (const auto& asset_ext : kAssetExtensions) {
      if (asset_ext.extension == extension) {
        return asset_ext.asset_type;
      }
    }
    return asset::type::EMPTY;
  }

  namespace {

    constinit asset::declaration_describer declaration_describer_fn = nullptr;

    /// what a file of declarations was last found to declare, by its path and the time it
    ///  was written. a scene names the same few files once an object, and reading one runs
    ///  the whole toolchain on it. what could not be read is not kept, and is read again
    struct described_file {
      std::filesystem::file_time_type written = {};
      opt<asset::type> type = std::nullopt;
      opt<std::string> name = std::nullopt;
    };

    std::mutex described_lock;

    ostd::unordered_map<std::string, described_file>& described_files() {
      static ostd::unordered_map<std::string, described_file> files;
      return files;
    }

    /// what a file of declarations declares; nothing, and why in the log, when it cannot
    ///  be said
    opt<asset::declared> describe(const filepath& file_path) {
      if (declaration_describer_fn == nullptr) {
        CORE_LOG_ERROR("'{}' is a file of declarations, and nothing that reads one has been started", file_path.string());
        return std::nullopt;
      }
      opt<asset::declared> found = declaration_describer_fn(file_path);
      if (!found.has_value()) {
        CORE_LOG_ERROR("'{}' could not be read as a file of declarations, or declares no asset", file_path.string());
      }
      return found;
    }

  }  // namespace

  void asset::set_declaration_describer(const declaration_describer describer) {
    declaration_describer_fn = describer;
    /// what was kept is what another reader said
    std::lock_guard lock(described_lock);
    described_files().clear();
  }

  asset::type asset::get_type_of_file(const filepath& file_path) {
    const asset::type by_ending = get_type_from_extension(file_path.extension().string());
    return by_ending == asset::ASSET_DECLARATION ? get_type_from_declaration(file_path) : by_ending;
  }

  namespace {

    template <typename T, typename Read>
    T described(const filepath& file_path, opt<T> described_file::* kept, const T& nothing, Read&& read) {
      std::error_code failed;
      const std::filesystem::file_time_type written = std::filesystem::last_write_time(file_path, failed);
      if (failed) {
        return read(file_path);  /// a file that is not there is the reader's to say
      }

      const std::string key = file_path.string();
      {
        std::lock_guard lock(described_lock);
        described_file& entry = described_files()[key];
        if (entry.written != written) {
          entry = { .written = written };
        }
        if ((entry.*kept).has_value()) {
          return *(entry.*kept);
        }
      }

      T found = read(file_path);
      if (found != nothing) {
        std::lock_guard lock(described_lock);
        described_file& entry = described_files()[key];
        if (entry.written == written) {
          entry.*kept = found;
        }
      }
      return found;
    }

    asset::type read_type_from_declaration(const filepath& file_path) {
      const opt<asset::declared> found = describe(file_path);
      if (!found.has_value()) {
        return asset::type::EMPTY;
      }
      switch (FNV(found->kind)) {
        case FNV("pipeline"): return asset::type::RENDERING_PIPELINE;
        case FNV("material"): return asset::type::MATERIAL;
        case FNV("input-map"): return asset::type::INPUT_MAP;
        case FNV("animation-graph"): return asset::type::ANIMATION_GRAPH;
        case FNV("surface-graph"): return asset::type::SURFACE_GRAPH;
        default:
          CORE_LOG_ERROR("'{}' declares a {}, which the engine does not load from a file of declarations yet", file_path.string(), found->kind);
          return asset::type::EMPTY;
      }
    }

    std::string read_name_from_declaration(const filepath& file_path) {
      const opt<asset::declared> found = describe(file_path);
      return found.has_value() ? found->name : std::string{};
    }

  }  // namespace

  asset::type asset::get_type_from_declaration(const filepath& file_path) {
    PROFILE_SECTION("asset::get_type_from_declaration");
    return described(file_path, &described_file::type, asset::type::EMPTY, &read_type_from_declaration);
  }

  std::string asset::get_name_from_declaration(const filepath& file_path) {
    PROFILE_SECTION("asset::get_name_from_declaration");
    return described(file_path, &described_file::name, std::string{}, &read_name_from_declaration);
  }

  ostd::vector<std::string> asset::get_supported_extensions(asset::type asset_type) {
    ostd::vector<std::string> extensions;
    for (const auto& asset_ext : kAssetExtensions) {
      if (asset_ext.asset_type == asset_type) {
        extensions.emplace_back(std::string{ asset_ext.extension });
      }
    }
    return extensions;
  }

  std::string asset::get_filesystem_directory() const {
    return get_filesystem_directory(asset_type);
  }

  std::string_view asset::kind_with_article(asset::type asset_type) {
    switch (asset_type) {
      case asset::TEXTURE: return "a texture";
      case asset::MODEL_SOURCE: return "a model";
      case asset::ANIMATION: return "an animation";
      case asset::AUDIO: return "a sound";
      case asset::MATERIAL: return "a material";
      case asset::FONT: return "a font";
      case asset::PREFAB: return "a prefab";
      case asset::ANIMATION_GRAPH: return "an animation graph";
      case asset::SURFACE_GRAPH: return "a surface graph";
      case asset::SCENE: return "a scene";
      case asset::INPUT_MAP: return "an input map";
      case asset::RENDERING_PIPELINE: return "a rendering pipeline";
      case asset::SCRIPT_PROJECT:
      case asset::SCRIPT_SOURCE:
      case asset::SCRIPT_FILE:
      case asset::SCRIPT: return "a script";
      default: return "a file of no kind that is loaded";
    }
  }

  std::string asset::get_filesystem_directory(asset::type asset_type) {
    switch (asset_type) {
      case asset::TEXTURE: return "textures";
      case asset::MODEL_SOURCE:
        return "models";
      case asset::ANIMATION:
      case asset::ANIMATION_GRAPH:
        return "animations";

      case asset::SCRIPT_PROJECT:
      case asset::SCRIPT_SOURCE:
      case asset::SCRIPT_FILE:
      case asset::SCRIPT:
        return "scripts";

      case asset::AUDIO:
        return "audio";

      case asset::SCENE:
        return "scenes";

      case asset::MATERIAL:
        return "materials";

      case asset::FONT:
        return "fonts";

      case asset::PREFAB:
        return "prefabs";

      case asset::INPUT_MAP:
      case asset::RENDERING_PIPELINE:
      default:
        return "misc";
    }
  }

  std::string_view asset::memory_path_ending(asset::type asset_type) {
    switch (asset_type) {
      case asset::MODEL_SOURCE: return ".modelsource";
      case asset::TEXTURE: return ".texture";
      case asset::MATERIAL: return ".material";
      case asset::AUDIO: return ".audioclip";
      case asset::ANIMATION: return ".animclip";
      default: return "";
    }
  }

  bool asset::is_memory_path(const std::string_view path) {
    for (const asset::type made : { asset::MODEL_SOURCE, asset::TEXTURE, asset::MATERIAL, asset::AUDIO, asset::ANIMATION }) {
      if (path.ends_with(memory_path_ending(made))) {
        return true;
      }
    }
    return false;
  }

}  // namespace other