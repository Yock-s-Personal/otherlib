/**
 * \file bindings/native_script_types.hpp
 * what the managed side asks when it looks a script type up by name, so that a name means
 * the type there that it means here
 **/
#ifndef OTHER_SCRIPTING_BINDINGS_NATIVE_SCRIPT_TYPES_HPP
#define OTHER_SCRIPTING_BINDINGS_NATIVE_SCRIPT_TYPES_HPP

#include <cstdint>

namespace other {
  namespace bindings {

    /// the type that full name means, by the answer for it or else by the rule. 0 when no
    ///  loaded type has the name
    int32_t native_script_type_chosen(const char* name, int32_t* type_id);
    /// another number whenever what a name means may have changed
    uint64_t native_script_type_stamp();

  }  // namespace bindings
}  // namespace other

#endif  // OTHER_SCRIPTING_BINDINGS_NATIVE_SCRIPT_TYPES_HPP
