/**
 * \file scripting/dotnet_bindings/storage_bindings.cpp
 **/
#include "scripting/dotnet_bindings/storage_bindings.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "scripting/main_thread_only.hpp"
#include "scripting/script_storage.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_of(const char* given) {
        return given != nullptr ? std::string_view{ given } : std::string_view{};
      }

    }  // namespace

    nbool32 native_storage_has(const char* store, const char* key) {
      ASSERT_MAIN_THREAD();
      return script_storage::has(text_of(store), text_of(key)) ? 1 : 0;
    }

    int64_t native_storage_get_int(const char* store, const char* key, const int64_t otherwise) {
      ASSERT_MAIN_THREAD();
      return script_storage::get_integer(text_of(store), text_of(key), otherwise);
    }

    nbool32 native_storage_set_int(const char* store, const char* key, const int64_t value) {
      ASSERT_MAIN_THREAD();
      return script_storage::set_integer(text_of(store), text_of(key), value) ? 1 : 0;
    }

    double native_storage_get_float(const char* store, const char* key, const double otherwise) {
      ASSERT_MAIN_THREAD();
      return script_storage::get_decimal(text_of(store), text_of(key), otherwise);
    }

    nbool32 native_storage_set_float(const char* store, const char* key, const double value) {
      ASSERT_MAIN_THREAD();
      return script_storage::set_decimal(text_of(store), text_of(key), value) ? 1 : 0;
    }

    nbool32 native_storage_get_bool(const char* store, const char* key, const nbool32 otherwise) {
      ASSERT_MAIN_THREAD();
      return script_storage::get_boolean(text_of(store), text_of(key), otherwise != 0) ? 1 : 0;
    }

    nbool32 native_storage_set_bool(const char* store, const char* key, const nbool32 value) {
      ASSERT_MAIN_THREAD();
      return script_storage::set_boolean(text_of(store), text_of(key), value != 0) ? 1 : 0;
    }

    const char* native_storage_get_text(const char* store, const char* key, const char* otherwise) {
      ASSERT_MAIN_THREAD();
      return returned_string(script_storage::get_text(text_of(store), text_of(key), text_of(otherwise)));
    }

    nbool32 native_storage_set_text(const char* store, const char* key, const char* value) {
      ASSERT_MAIN_THREAD();
      return script_storage::set_text(text_of(store), text_of(key), text_of(value)) ? 1 : 0;
    }

    void native_storage_get_vector(const char* store, const char* key, float* value, const int32_t parts) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(value != nullptr && parts >= 2 && parts <= 4, "A kept vector is 2 to 4 numbers and is written somewhere.");
      glm::vec4 otherwise = { 0.f, 0.f, 0.f, 0.f };
      for (int32_t i = 0; i < parts; ++i) {
        otherwise[i] = value[i];
      }
      const glm::vec4 read = script_storage::get_vector(text_of(store), text_of(key), otherwise, static_cast<size_t>(parts));
      for (int32_t i = 0; i < parts; ++i) {
        value[i] = read[i];
      }
    }

    nbool32 native_storage_set_vector(const char* store, const char* key, const float* value, const int32_t parts) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(value != nullptr && parts >= 2 && parts <= 4, "A kept vector is 2 to 4 numbers.");
      glm::vec4 given = { 0.f, 0.f, 0.f, 0.f };
      for (int32_t i = 0; i < parts; ++i) {
        given[i] = value[i];
      }
      return script_storage::set_vector(text_of(store), text_of(key), given, static_cast<size_t>(parts)) ? 1 : 0;
    }

    nbool32 native_storage_remove(const char* store, const char* key) {
      ASSERT_MAIN_THREAD();
      return script_storage::remove(text_of(store), text_of(key)) ? 1 : 0;
    }

    nbool32 native_storage_clear(const char* store) {
      ASSERT_MAIN_THREAD();
      return script_storage::clear(text_of(store)) ? 1 : 0;
    }

    nbool32 native_storage_save(const char* store) {
      ASSERT_MAIN_THREAD();
      return script_storage::save(text_of(store)) ? 1 : 0;
    }

    nbool32 native_storage_save_all() {
      ASSERT_MAIN_THREAD();
      return script_storage::save_all() ? 1 : 0;
    }

    int32_t native_storage_read_file(const char* name, uint8_t* out_bytes, const int32_t room) {
      ASSERT_MAIN_THREAD();
      const opt<std::string> contents = script_storage::read_file(text_of(name));
      if (!contents.has_value()) {
        return -1;
      }
      if (out_bytes != nullptr && room > 0) {
        std::memcpy(out_bytes, contents->data(), std::min(static_cast<size_t>(room), contents->size()));
      }
      return static_cast<int32_t>(contents->size());
    }

    nbool32 native_storage_write_file(const char* name, const uint8_t* bytes, const int32_t count) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(count == 0 || bytes != nullptr, "A file's bytes are read from somewhere.");
      const std::string_view contents = count > 0 ? std::string_view{ reinterpret_cast<const char*>(bytes), static_cast<size_t>(count) } : std::string_view{};
      return script_storage::write_file(text_of(name), contents) ? 1 : 0;
    }

    nbool32 native_storage_has_file(const char* name) {
      ASSERT_MAIN_THREAD();
      return script_storage::has_file(text_of(name)) ? 1 : 0;
    }

    nbool32 native_storage_delete_file(const char* name) {
      ASSERT_MAIN_THREAD();
      return script_storage::delete_file(text_of(name)) ? 1 : 0;
    }

    const char* native_storage_folder() {
      ASSERT_MAIN_THREAD();
      return returned_string(script_storage::folder().generic_string());
    }

  }  // namespace bindings
}  // namespace other
