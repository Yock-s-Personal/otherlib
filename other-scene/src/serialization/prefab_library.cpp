/**
 * \file serialization/prefab_library.cpp
 **/
#include "serialization/prefab_library.hpp"

#include <system_error>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "serialization/prefab_link.hpp"
#include "serialization/scene_serializer.hpp"

namespace other {
  namespace serialization {
    namespace {

      /// when a file was last written. nothing for a file that is not there
      opt<std::filesystem::file_time_type> written_at(const filepath& file) {
        std::error_code failed;
        const std::filesystem::file_time_type at = std::filesystem::last_write_time(file, failed);
        return failed ? std::nullopt : opt<std::filesystem::file_time_type>{ at };
      }

    }  // namespace

    std::string prefab_library::key_of(const filepath& file) {
      return file.lexically_normal().generic_string();
    }

    const scene_document* prefab_library::get(const filepath& file) {
      PROFILE_SECTION("prefab_library::get");
      const opt<std::filesystem::file_time_type> written = written_at(file);
      const std::string key = key_of(file);
      auto found = read.find(key);
      if (found != read.end() && written.has_value() && found->second.written == *written) {
        return found->second.document.has_value() ? &*found->second.document : nullptr;
      }
      if (!written.has_value()) {
        if (found == read.end() || found->second.document.has_value()) {
          CORE_LOG_ERROR("The prefab '{}' is not there to be read.", file.string());
        }
        replace(file, read_prefab{});
        return nullptr;
      }

      read_prefab fresh = { .document = std::nullopt, .written = *written };
      scene_parse_result parsed = load_scene_document(file);
      if (!parsed.success()) {
        CORE_LOG_ERROR("The prefab '{}' cannot be read: {}", file.string(), parsed.error);
      } else if (parsed.document->objects.empty()) {
        CORE_LOG_ERROR("The prefab '{}' holds no object.", file.string());
      } else {
        /// a prefab is one object and what is under it, and is of no prefab itself
        scene_document document = has_linked_instances(*parsed.document) ? expand_instances(*parsed.document, nullptr) : std::move(*parsed.document);
        strip_prefab_links(document);
        fresh.document = std::move(document);
      }
      const read_prefab& now = replace(file, std::move(fresh));
      return now.document.has_value() ? &*now.document : nullptr;
    }

    prefab_library::read_prefab& prefab_library::replace(const filepath& file, read_prefab fresh) {
      const std::string key = key_of(file);
      fresh.file = file;
      if (const auto was = read.find(key); was != read.end() && keeping) {
        /// the oldest is what the scenes are made of, however many times the file is written
        fresh.before = was->second.before.has_value() ? std::move(was->second.before) : std::move(was->second.document);
      }
      return read.insert_or_assign(key, std::move(fresh)).first->second;
    }

    void prefab_library::keep_replaced(bool keep) {
      keeping = keep;
    }

    bool prefab_library::read_stale() {
      PROFILE_SECTION("prefab_library::read_stale");
      ostd::vector<filepath> changed = {};
      for (const auto& [key, entry] : read) {
        if (stale(entry.file)) {
          changed.push_back(entry.file);
        }
      }
      for (const filepath& file : changed) {
        get(file);
      }
      return !changed.empty();
    }

    ostd::vector<filepath> prefab_library::replaced_files() const {
      ostd::vector<filepath> files = {};
      for (const auto& [key, entry] : read) {
        if (entry.before.has_value()) {
          files.push_back(entry.file);
        }
      }
      return files;
    }

    const scene_document* prefab_library::replaced(const filepath& file) const {
      const auto found = read.find(key_of(file));
      return found != read.end() && found->second.before.has_value() ? &*found->second.before : nullptr;
    }

    void prefab_library::settle(const filepath& file) {
      if (const auto found = read.find(key_of(file)); found != read.end()) {
        found->second.before.reset();
      }
    }

    bool prefab_library::stale(const filepath& file) const {
      const auto found = read.find(key_of(file));
      if (found == read.end()) {
        return false;
      }
      const opt<std::filesystem::file_time_type> written = written_at(file);
      return !written.has_value() ? found->second.document.has_value() : found->second.written != *written;
    }

    const scene_document* prefab_library::held(const filepath& file) const {
      const auto found = read.find(key_of(file));
      return found != read.end() && found->second.document.has_value() ? &*found->second.document : nullptr;
    }

    void prefab_library::put(const filepath& file, scene_document doc) {
      replace(file, read_prefab{ .document = std::move(doc), .written = written_at(file).value_or(std::filesystem::file_time_type{}) });
    }

    void prefab_library::forget(const filepath& file) {
      read.erase(key_of(file));
    }

    void prefab_library::clear() {
      read.clear();
    }

    prefab_library& prefabs() {
      static prefab_library library;
      return library;
    }

  }  // namespace serialization
}  // namespace other
