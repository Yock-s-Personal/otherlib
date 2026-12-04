/**
 * \file scripting/script_storage.cpp
 **/
#include "scripting/script_storage.hpp"

#include <charconv>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>

#include <toml++/toml.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"

namespace other {
  namespace script_storage {
    namespace {

      constexpr size_t kLongestName = 64;

      struct stored {
        kind what = kind::NONE;
        int64_t integer = 0;
        double decimal = 0.0;
        std::string text;
        glm::vec4 vector = {};
      };

      struct store {
        ostd::map<std::string, stored> values;
        /// since it was read or last written
        bool changed = false;
      };

      struct kept {
        filepath folder;
        ostd::map<std::string, store> stores;
      };

      kept& state() {
        static kept all;
        return all;
      }

      size_t parts_of(const kind what) {
        switch (what) {
          case kind::VEC2: return 2;
          case kind::VEC3: return 3;
          case kind::VEC4: return 4;
          default: return 0;
        }
      }

      filepath file_of(const std::string_view name) {
        return state().folder / std::format("{}.toml", name);
      }

      /// a float as the double a file shows with the float's own digits: 0.1f is 0.1
      double shown(const float value) {
        char digits[32] = {};
        const std::to_chars_result written = std::to_chars(digits, digits + sizeof(digits), value);
        double read = static_cast<double>(value);
        std::from_chars(digits, written.ptr, read);
        return read;
      }

      opt<stored> read_value(const toml::node& node) {
        if (const toml::value<int64_t>* whole = node.as_integer(); whole != nullptr) {
          return stored{ .what = kind::INTEGER, .integer = whole->get() };
        }
        if (const toml::value<double>* number = node.as_floating_point(); number != nullptr) {
          return stored{ .what = kind::DECIMAL, .decimal = number->get() };
        }
        if (const toml::value<bool>* flag = node.as_boolean(); flag != nullptr) {
          return stored{ .what = kind::BOOLEAN, .integer = flag->get() ? 1 : 0 };
        }
        if (const toml::value<std::string>* text = node.as_string(); text != nullptr) {
          return stored{ .what = kind::TEXT, .text = text->get() };
        }
        if (const toml::array* list = node.as_array(); list != nullptr && list->size() >= 2 && list->size() <= 4) {
          stored made = { .what = list->size() == 2 ? kind::VEC2 : list->size() == 3 ? kind::VEC3 :
                                                                                       kind::VEC4 };
          for (size_t i = 0; i < list->size(); ++i) {
            const opt<double> part = (*list)[i].value<double>();
            if (!part.has_value()) {
              return std::nullopt;
            }
            made.vector[static_cast<glm::length_t>(i)] = static_cast<float>(*part);
          }
          return made;
        }
        return std::nullopt;
      }

      void read_into(store& into, const std::string_view name) {
        const filepath file = file_of(name);
        std::error_code ec;
        if (state().folder.empty() || !std::filesystem::is_regular_file(file, ec)) {
          return;
        }
        toml::table table;
        try {
          table = toml::parse_file(file.string());
        } catch (const std::exception& e) {
          CORE_LOG_ERROR("The saved data '{}' could not be read, and is taken as empty: {}", file.string(), e.what());
          return;
        }
        for (const auto& [key, node] : table) {
          if (opt<stored> value = read_value(node); value.has_value()) {
            into.values[std::string{ key.str() }] = std::move(*value);
          } else {
            CORE_LOG_WARN("The saved data '{}' has '{}' as something no store keeps: it is left out.", file.string(), key.str());
          }
        }
      }

      /// the store by that name, read from its file the first time it is asked for. null
      ///  for a name that is none
      store* find_store(const std::string_view name) {
        if (!is_name(name)) {
          return nullptr;
        }
        auto& stores = state().stores;
        if (const auto it = stores.find(std::string{ name }); it != stores.end()) {
          return &it->second;
        }
        store& made = stores[std::string{ name }];
        read_into(made, name);
        return &made;
      }

      const stored* find_value(const std::string_view store_name, const std::string_view key) {
        const store* in = find_store(store_name);
        if (in == nullptr) {
          return nullptr;
        }
        const auto it = in->values.find(std::string{ key });
        return it != in->values.end() ? &it->second : nullptr;
      }

      bool put(const std::string_view store_name, const std::string_view key, stored value) {
        store* in = find_store(store_name);
        if (in == nullptr || key.empty()) {
          CORE_LOG_ERROR("Nothing was kept as '{}' in the store '{}': a store's name is letters, digits, '-', '_' and '.', and a value has a name.", key, store_name);
          return false;
        }
        in->values[std::string{ key }] = std::move(value);
        in->changed = true;
        return true;
      }

      /// the whole of a file put in a new one that then takes the old one's place
      bool replace_file(const filepath& file, const std::string_view contents) {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec) {
          CORE_LOG_ERROR("The folder '{}' for saved data could not be made: {}", file.parent_path().string(), ec.message());
          return false;
        }
        filepath fresh = file;
        fresh += ".new";
        {
          std::ofstream out{ fresh, std::ios::binary | std::ios::trunc };
          out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
          out.flush();
          if (!out.good()) {
            CORE_LOG_ERROR("The saved data '{}' could not be written.", fresh.string());
            return false;
          }
        }
        std::filesystem::rename(fresh, file, ec);
        if (ec) {
          CORE_LOG_ERROR("The saved data '{}' could not take the place of the old: {}", file.string(), ec.message());
          std::filesystem::remove(fresh, ec);
          return false;
        }
        return true;
      }

      bool write_store(store& out, const std::string_view name) {
        if (state().folder.empty()) {
          CORE_LOG_WARN("The store '{}' was not saved: there is no project open to keep it for.", name);
          return false;
        }
        toml::table table;
        for (const auto& [key, value] : out.values) {
          switch (value.what) {
            case kind::INTEGER: table.insert(key, value.integer); break;
            case kind::DECIMAL: table.insert(key, value.decimal); break;
            case kind::BOOLEAN: table.insert(key, value.integer != 0); break;
            case kind::TEXT: table.insert(key, value.text); break;
            case kind::VEC2:
            case kind::VEC3:
            case kind::VEC4: {
              toml::array parts;
              for (size_t i = 0; i < parts_of(value.what); ++i) {
                parts.push_back(shown(value.vector[static_cast<glm::length_t>(i)]));
              }
              table.insert(key, std::move(parts));
            } break;

            default: break;
          }
        }
        std::ostringstream text;
        text << table << "\n";
        if (!replace_file(file_of(name), text.str())) {
          return false;
        }
        out.changed = false;
        return true;
      }

      std::string folder_name_of(const std::string_view text) {
        std::string name;
        for (const char c : text) {
          const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_' || c == '.';
          name.push_back(plain ? c : '_');
        }
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) {
          name.pop_back();
        }
        return name;
      }

    }  // namespace

    filepath folder_for(const std::string_view configured, const filepath& project_file, const std::string_view project_name, const bool packaged) {
      if (!configured.empty()) {
        return filepath{ configured };
      }
      if (!packaged) {
        return project_file.parent_path() / ".other" / "saved";
      }
      std::string name = folder_name_of(project_name);
      if (name.empty()) {
        name = folder_name_of(project_file.stem().string());
      }
      return get_app_data_folder(name.empty() ? std::string_view{ "OtherGame" } : std::string_view{ name }) / "saved";
    }

    void set_folder(const filepath& folder) {
      state().folder = folder;
      state().stores.clear();
    }

    const filepath& folder() {
      return state().folder;
    }

    bool is_name(const std::string_view name) {
      if (name.empty() || name.size() > kLongestName || name.front() == '.') {
        return false;
      }
      return std::ranges::all_of(name, [](const char c) -> bool {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
      });
    }

    bool has(const std::string_view store_name, const std::string_view key) {
      return find_value(store_name, key) != nullptr;
    }

    kind kind_of(const std::string_view store_name, const std::string_view key) {
      const stored* value = find_value(store_name, key);
      return value != nullptr ? value->what : kind::NONE;
    }

    ostd::vector<std::string> keys(const std::string_view store_name) {
      ostd::vector<std::string> names;
      if (const store* in = find_store(store_name); in != nullptr) {
        for (const auto& [key, value] : in->values) {
          names.push_back(key);
        }
      }
      return names;
    }

    int64_t get_integer(const std::string_view store_name, const std::string_view key, const int64_t otherwise) {
      const stored* value = find_value(store_name, key);
      if (value == nullptr) {
        return otherwise;
      }
      if (value->what == kind::INTEGER) {
        return value->integer;
      }
      /// a float is a whole number when it has no fraction, as a file written by hand may have it
      if (value->what == kind::DECIMAL && std::floor(value->decimal) == value->decimal && std::abs(value->decimal) < 9.0e18) {
        return static_cast<int64_t>(value->decimal);
      }
      return otherwise;
    }

    double get_decimal(const std::string_view store_name, const std::string_view key, const double otherwise) {
      const stored* value = find_value(store_name, key);
      if (value == nullptr) {
        return otherwise;
      }
      if (value->what == kind::DECIMAL) {
        return value->decimal;
      }
      return value->what == kind::INTEGER ? static_cast<double>(value->integer) : otherwise;
    }

    bool get_boolean(const std::string_view store_name, const std::string_view key, const bool otherwise) {
      const stored* value = find_value(store_name, key);
      return value != nullptr && value->what == kind::BOOLEAN ? value->integer != 0 : otherwise;
    }

    std::string get_text(const std::string_view store_name, const std::string_view key, const std::string_view otherwise) {
      const stored* value = find_value(store_name, key);
      return value != nullptr && value->what == kind::TEXT ? value->text : std::string{ otherwise };
    }

    glm::vec4 get_vector(const std::string_view store_name, const std::string_view key, const glm::vec4& otherwise, const size_t parts) {
      const stored* value = find_value(store_name, key);
      return value != nullptr && parts_of(value->what) == parts && parts != 0 ? value->vector : otherwise;
    }

    bool set_integer(const std::string_view store_name, const std::string_view key, const int64_t value) {
      return put(store_name, key, { .what = kind::INTEGER, .integer = value });
    }

    bool set_decimal(const std::string_view store_name, const std::string_view key, const double value) {
      if (!std::isfinite(value)) {
        CORE_LOG_ERROR("'{}' was not kept in the store '{}': it is no number a file holds.", key, store_name);
        return false;
      }
      return put(store_name, key, { .what = kind::DECIMAL, .decimal = value });
    }

    bool set_boolean(const std::string_view store_name, const std::string_view key, const bool value) {
      return put(store_name, key, { .what = kind::BOOLEAN, .integer = value ? 1 : 0 });
    }

    bool set_text(const std::string_view store_name, const std::string_view key, const std::string_view value) {
      return put(store_name, key, { .what = kind::TEXT, .text = std::string{ value } });
    }

    bool set_vector(const std::string_view store_name, const std::string_view key, const glm::vec4& value, const size_t parts) {
      if (parts < 2 || parts > 4 || !std::isfinite(value.x + value.y + value.z + value.w)) {
        CORE_LOG_ERROR("'{}' was not kept in the store '{}': it is no vector a file holds.", key, store_name);
        return false;
      }
      glm::vec4 kept_parts = { 0.f, 0.f, 0.f, 0.f };
      for (size_t i = 0; i < parts; ++i) {
        kept_parts[static_cast<glm::length_t>(i)] = value[static_cast<glm::length_t>(i)];
      }
      return put(store_name, key, { .what = parts == 2 ? kind::VEC2 : parts == 3 ? kind::VEC3 :
                                                                                   kind::VEC4,
                                    .vector = kept_parts });
    }

    bool remove(const std::string_view store_name, const std::string_view key) {
      store* in = find_store(store_name);
      if (in == nullptr || in->values.erase(std::string{ key }) == 0) {
        return false;
      }
      in->changed = true;
      return true;
    }

    bool clear(const std::string_view store_name) {
      store* in = find_store(store_name);
      if (in == nullptr) {
        return false;
      }
      in->changed = in->changed || !in->values.empty();
      in->values.clear();
      return true;
    }

    bool save(const std::string_view store_name) {
      PROFILE_SECTION("script_storage::save");
      store* in = find_store(store_name);
      if (in == nullptr) {
        CORE_LOG_ERROR("'{}' is no store's name: nothing was saved.", store_name);
        return false;
      }
      return write_store(*in, store_name);
    }

    bool save_all() {
      PROFILE_SECTION("script_storage::save_all");
      bool all_written = true;
      for (auto& [name, in] : state().stores) {
        if (in.changed) {
          all_written = write_store(in, name) && all_written;
        }
      }
      return all_written;
    }

    void end_play() {
      if (!state().folder.empty()) {
        save_all();
      }
      state().stores.clear();
    }

    opt<std::string> read_file(const std::string_view name) {
      PROFILE_SECTION("script_storage::read_file");
      if (!is_name(name) || state().folder.empty()) {
        return std::nullopt;
      }
      std::ifstream in{ state().folder / name, std::ios::binary };
      if (!in.is_open()) {
        return std::nullopt;
      }
      std::ostringstream contents;
      contents << in.rdbuf();
      return contents.str();
    }

    bool write_file(const std::string_view name, const std::string_view contents) {
      PROFILE_SECTION("script_storage::write_file");
      if (!is_name(name)) {
        CORE_LOG_ERROR("'{}' is no name for a saved file: it is letters, digits, '-', '_' and '.', and no path.", name);
        return false;
      }
      if (state().folder.empty()) {
        CORE_LOG_WARN("The file '{}' was not saved: there is no project open to keep it for.", name);
        return false;
      }
      return replace_file(state().folder / name, contents);
    }

    bool has_file(const std::string_view name) {
      std::error_code ec;
      return is_name(name) && !state().folder.empty() && std::filesystem::is_regular_file(state().folder / name, ec);
    }

    bool delete_file(const std::string_view name) {
      std::error_code ec;
      return is_name(name) && !state().folder.empty() && std::filesystem::remove(state().folder / name, ec);
    }

  }  // namespace script_storage
}  // namespace other
