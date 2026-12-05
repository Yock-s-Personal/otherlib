/**
 * \file bindings/native_script_types.cpp
 **/
#include "bindings/native_script_types.hpp"

#include "dotnet/type_cache.hpp"
#include "script/scripting_environment.hpp"

namespace other {
  namespace bindings {

    int32_t native_script_type_chosen(const char* name, int32_t* type_id) {
      scripting_environment* env = subsystem<scripting_environment>::get();
      if (env == nullptr || name == nullptr || type_id == nullptr) {
        return 0;
      }
      const dotnet_type* type = env->get_dotnet_host().get_type_cache()->get_type(std::string_view{ name });
      if (type == nullptr) {
        return 0;
      }
      *type_id = type->dotnet_id;
      return 1;
    }

    uint64_t native_script_type_stamp() {
      scripting_environment* env = subsystem<scripting_environment>::get();
      return env != nullptr ? env->get_dotnet_host().get_type_cache()->stamp() : 0;
    }

  }  // namespace bindings
}  // namespace other
