/**
 * \file scripting/dotnet_bindings/storage_bindings.hpp
 * what C# asks of what a game keeps from one run to the next (Other.Storage)
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_STORAGE_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_STORAGE_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    nbool32 native_storage_has(const char* store, const char* key);

    int64_t native_storage_get_int(const char* store, const char* key, int64_t otherwise);
    nbool32 native_storage_set_int(const char* store, const char* key, int64_t value);
    double native_storage_get_float(const char* store, const char* key, double otherwise);
    nbool32 native_storage_set_float(const char* store, const char* key, double value);
    nbool32 native_storage_get_bool(const char* store, const char* key, nbool32 otherwise);
    nbool32 native_storage_set_bool(const char* store, const char* key, nbool32 value);
    const char* native_storage_get_text(const char* store, const char* key, const char* otherwise);
    nbool32 native_storage_set_text(const char* store, const char* key, const char* value);
    /// parts is 2, 3 or 4. value has what to give when the store has none, and is
    ///  written over with what it has
    void native_storage_get_vector(const char* store, const char* key, float* value, int32_t parts);
    nbool32 native_storage_set_vector(const char* store, const char* key, const float* value, int32_t parts);

    nbool32 native_storage_remove(const char* store, const char* key);
    nbool32 native_storage_clear(const char* store);
    nbool32 native_storage_save(const char* store);
    nbool32 native_storage_save_all();

    /// how many bytes the file is, and as many as there is room for written. below 0 for
    ///  a file there is none of
    int32_t native_storage_read_file(const char* name, uint8_t* out_bytes, int32_t room);
    nbool32 native_storage_write_file(const char* name, const uint8_t* bytes, int32_t count);
    nbool32 native_storage_has_file(const char* name);
    nbool32 native_storage_delete_file(const char* name);
    const char* native_storage_folder();

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_STORAGE_BINDINGS_HPP
