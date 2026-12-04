/**
 * \file scripting/script_values.hpp
 *
 * one value as it crosses to a script and comes from one: what an event carries and what
 * a message to an object's scripts is sent with. a number, a text, a vector, a quaternion,
 * or a short list of such values by name
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_VALUES_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_VALUES_HPP

#include <type_traits>

#include "core/defines.hpp"
#include "core/named_values.hpp"
#include "core/value.hpp"

namespace other {
  namespace script_values {

    /// what the value is. ScriptValues.Kind in other-csharp/src/core/script-values.cs is
    ///  the same list in the same order
    enum class kind : int32_t {
      NONE = 0,
      BOOL = 1,
      INT32 = 2,
      UINT32 = 3,
      INT64 = 4,
      UINT64 = 5,
      FLOAT = 6,
      DOUBLE = 7,
      TEXT = 8,
      VEC2 = 9,
      VEC3 = 10,
      VEC4 = 11,
      /// x y z w
      QUAT = 12,
      /// a list of named_record, as many as the count says
      NAMED = 13,
      /// these two only as one of a list's values: alone, an object and an asset are their ids
      OBJECT = 14,
      ASSET = 15,
    };

    /// one of a list of named values. its kind is BOOL, INT64, DOUBLE, TEXT, VEC2 to VEC4,
    ///  QUAT, OBJECT or ASSET. ScriptValues.Named is the same
    struct named_record {
      const char* name = nullptr;
      /// not ended with a zero: text_length says how long
      const char* text = nullptr;
      /// BOOL as 0 or 1, INT64, and OBJECT and ASSET as the id
      int64_t integer = 0;
      double decimal = 0.0;
      float parts[4] = {};
      int32_t what = 0;
      int32_t text_length = 0;
    };
    static_assert(sizeof(named_record) == 56, "ScriptValues.Named in C# is laid out as this is.");

    /// called once with the value as a script takes it: what it is, where its bytes are,
    ///  and how many (a text's bytes, a vector's numbers, a list's records). the bytes are
    ///  there for as long as the call
    using taker = void (*)(void* context, kind what, const void* data, int32_t count);
    void give(const value& data, taker to, void* context);

    template <typename F>
    void give(const value& data, F&& to) {
      give(
        data, [](void* context, const kind what, const void* bytes, const int32_t count) { (*static_cast<std::remove_reference_t<F>*>(context))(what, bytes, count); }, &to);
    }

    /// what a script handed over. a text ends with a zero and its count is not read;
    ///  nothing for NONE and for a kind that is none
    value take(kind what, const void* data, int32_t count);
    named_values take_named(const named_record* records, int32_t count);

  }  // namespace script_values
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_VALUES_HPP
