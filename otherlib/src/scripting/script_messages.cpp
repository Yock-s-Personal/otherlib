/**
 * \file scripting/script_messages.cpp
 **/
#include "scripting/script_messages.hpp"

#include <string>

#include "core/profiler.hpp"

#include "script/behavior.hpp"

#include "scene/scene.hpp"

#include "scripting/other_abi.hpp"
#include "scripting/script_values.hpp"

namespace other {
  namespace script_messages {

    opt<size_t> send(const natural_t object, const std::string_view name, const value& data) {
      PROFILE_SECTION("script_messages::send");
      scene* in = abi::oe_scene_or_none();
      if (in == nullptr || name.empty() || !in->has_object(object)) {
        return std::nullopt;
      }

      const std::string named{ name };
      size_t took = 0;
      script_values::give(data, [&](const script_values::kind what, const void* bytes, const int32_t count) {
        took = in->send_message(object, { .name = named.c_str(), .kind = static_cast<int32_t>(what), .count = count, .data = bytes });
      });
      return took;
    }

  }  // namespace script_messages
}  // namespace other
