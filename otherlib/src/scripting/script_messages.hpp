/**
 * \file scripting/script_messages.hpp
 *
 * a message to an object's scripts: a name, and one value with it or none. each behaviour
 * of the object that has something by that name takes it, and one that has not is passed by
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_MESSAGES_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_MESSAGES_HPP

#include <string_view>

#include "core/defines.hpp"
#include "core/value.hpp"

namespace other {
  namespace script_messages {

    /// how many of the object's behaviours took it. none when there is no scene, or the
    ///  scene has no such object, or the message has no name
    opt<size_t> send(natural_t object, const std::string_view name, const value& data);

  }  // namespace script_messages
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_MESSAGES_HPP
