/**
 * \file scripting/dotnet_bindings/asset_database_bindings.cpp
 **/
#include "scripting/dotnet_bindings/asset_database_bindings.hpp"

#include <string_view>
#include <vector>

#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/asset_system.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/main_thread_only.hpp"

#include "asset/asset_database.hpp"

namespace other {
  namespace bindings {
    namespace {

      constexpr std::string_view kNoDatabase = "This driver keeps no database of assets.";

      /// what list and referrers last found, by id. built the first time it is asked for:
      ///  a container with static storage would be built before the arena is there
      ostd::vector<natural_t>& listed() {
        static ostd::vector<natural_t> ids;
        return ids;
      }

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      asset_system* assets() {
        driver* native_driver = detail::get_dotnet_native_driver_unchecked();
        if (native_driver == nullptr || !native_driver->get_kernel().has_core_system<asset_system>()) {
          return nullptr;
        }
        return &native_driver->get_kernel().get_core_system<asset_system>();
      }

      /// null where the driver keeps none
      asset_database* database() {
        asset_system* system = assets();
        return system != nullptr ? system->get_asset_database() : nullptr;
      }

      void describe(const asset_entry* entry, int32_t* out_root, int32_t* out_kind, nbool32* out_folder, uint64_t* out_size, int64_t* out_modified) {
        *out_root = entry != nullptr ? static_cast<int32_t>(entry->root) : -1;
        *out_kind = static_cast<int32_t>(entry != nullptr ? entry->kind : asset::EMPTY);
        *out_folder = entry != nullptr && entry->folder;
        *out_size = entry != nullptr ? entry->size : 0;
        *out_modified = entry != nullptr ? entry->modified : 0;
      }

      int32_t keep(const ostd::vector<const asset_entry*>& found) {
        listed().clear();
        for (const asset_entry* entry : found) {
          listed().push_back(entry->id);
        }
        return static_cast<int32_t>(listed().size());
      }

    }  // namespace

    nbool32 native_assets_available() {
      return database() != nullptr;
    }

    uint64_t native_assets_revision() {
      const asset_database* all = database();
      return all != nullptr ? all->revision() : 0;
    }

    int32_t native_assets_root_count() {
      const asset_database* all = database();
      return all != nullptr ? static_cast<int32_t>(all->roots().size()) : 0;
    }

    const char* native_assets_root_at(int32_t index, nbool32* out_writable) {
      *out_writable = false;
      const asset_database* all = database();
      if (all == nullptr || index < 0 || static_cast<size_t>(index) >= all->roots().size()) {
        return returned_string({});
      }
      *out_writable = all->roots()[index].writable;
      return returned_string(all->roots()[index].name);
    }

    const char* native_assets_root_folder(int32_t index) {
      const asset_database* all = database();
      if (all == nullptr || index < 0 || static_cast<size_t>(index) >= all->roots().size()) {
        return returned_string({});
      }
      return returned_string(all->roots()[index].folder.generic_string());
    }

    int32_t native_assets_list(int32_t root, const char* under, const char* text, uint32_t kinds, uint32_t flags) {
      PROFILE_SECTION("bindings::native_assets_list");
      const asset_database* all = database();
      if (all == nullptr) {
        listed().clear();
        return 0;
      }
      asset_query query = {
        .under = std::string{ text_of(under) },
        .recursive = (flags & 1u) != 0,
        .text = std::string{ text_of(text) },
        .kinds = kinds,
        .folders = (flags & 2u) != 0,
        .files = (flags & 8u) == 0,
        .other_files = (flags & 4u) != 0,
      };
      if (root >= 0) {
        query.root = static_cast<uint32_t>(root);
      }
      return keep(all->list(query));
    }

    int32_t native_assets_referrers(natural_t id) {
      PROFILE_SECTION("bindings::native_assets_referrers");
      asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      if (entry == nullptr) {
        listed().clear();
        return 0;
      }
      return keep(all->referrers_of(*entry));
    }

    int32_t native_assets_referrers_when_read(natural_t id) {
      asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      if (entry == nullptr) {
        listed().clear();
        return 0;
      }
      opt<ostd::vector<const asset_entry*>> read = all->referrers_when_read(*entry);
      return read.has_value() ? keep(*read) : -1;
    }

    const char* native_assets_listed(int32_t index, natural_t* out_id, int32_t* out_root, int32_t* out_kind, nbool32* out_folder, uint64_t* out_size, int64_t* out_modified) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr && index >= 0 && static_cast<size_t>(index) < listed().size() ? all->find(listed()[index]) : nullptr;
      *out_id = entry != nullptr ? entry->id : 0;
      describe(entry, out_root, out_kind, out_folder, out_size, out_modified);
      return returned_string(entry != nullptr ? std::string_view{ entry->path } : std::string_view{});
    }

    natural_t native_assets_find(const char* written) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find_written(text_of(written)) : nullptr;
      return entry != nullptr ? entry->id : 0;
    }

    nbool32 native_assets_get(natural_t id, int32_t* out_root, int32_t* out_kind, nbool32* out_folder, uint64_t* out_size, int64_t* out_modified) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      describe(entry, out_root, out_kind, out_folder, out_size, out_modified);
      return entry != nullptr;
    }

    const char* native_assets_path(natural_t id) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      return returned_string(entry != nullptr ? std::string_view{ entry->path } : std::string_view{});
    }

    const char* native_assets_written(natural_t id) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      return returned_string(entry != nullptr ? all->written(*entry) : std::string{});
    }

    const char* native_assets_file(natural_t id) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      return returned_string(entry != nullptr ? all->file_of(*entry).generic_string() : std::string{});
    }

    int32_t native_assets_load_state(natural_t id) {
      const asset_database* all = database();
      const asset_entry* entry = all != nullptr ? all->find(id) : nullptr;
      if (entry == nullptr || entry->folder) {
        return -1;
      }
      asset_system* system = assets();
      const filepath file = all->file_of(*entry);
      const natural_t loaded = system->get_asset_id_from_path(file);
      if (loaded != 0) {
        return static_cast<int32_t>(system->get_asset_state(loaded));
      }
      /// one whose last load failed is no asset of the engine's now, and is not one it
      ///  was never asked for either
      return system->get_asset_manager()->load_failed(file) ? static_cast<int32_t>(asset_state::ERROR_STATE) : -1;
    }

    const char* native_assets_make_folder(int32_t root, const char* parent, const char* name) {
      asset_database* all = database();
      if (all == nullptr || root < 0) {
        return returned_string(kNoDatabase);
      }
      return returned_string(all->make_folder(static_cast<uint32_t>(root), text_of(parent), text_of(name)));
    }

    const char* native_assets_rename(natural_t id, const char* name) {
      asset_database* all = database();
      return returned_string(all != nullptr ? all->rename(id, text_of(name)) : std::string{ kNoDatabase });
    }

    const char* native_assets_move(natural_t id, const char* folder) {
      asset_database* all = database();
      return returned_string(all != nullptr ? all->move(id, text_of(folder)) : std::string{ kNoDatabase });
    }

    const char* native_assets_remove(natural_t id) {
      asset_database* all = database();
      return returned_string(all != nullptr ? all->remove(id) : std::string{ kNoDatabase });
    }

    void native_assets_refresh() {
      if (asset_database* all = database(); all != nullptr) {
        all->refresh();
      }
    }

    const char* native_assets_kind_name(int32_t kind) {
      if (kind < 0 || static_cast<size_t>(kind) >= kNumAssetTypes) {
        return returned_string({});
      }
      return returned_string(kAssetTypeNames[static_cast<size_t>(kind)].display_name);
    }

  }  // namespace bindings
}  // namespace other
