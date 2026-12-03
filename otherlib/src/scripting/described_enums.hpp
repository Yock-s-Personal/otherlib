/**
 * \file scripting/described_enums.hpp
 * the enums whose values' names in the code do not make the names to show. said here, in
 * one place every describer of a field includes, so that an enum has one description
 **/
#ifndef OTHERLIB_SCRIPTING_DESCRIBED_ENUMS_HPP
#define OTHERLIB_SCRIPTING_DESCRIBED_ENUMS_HPP

#include <string_view>

#include "object/ui_button_component.hpp"

#include "scripting/enum_description.hpp"

#include "audio/audio_environment.hpp"

namespace other {

  template <>
  struct enum_display_names<audio_bus> {
    constexpr static std::string_view kNames[] = { "Master", "Music", "SFX", "UI" };
  };

  template <>
  struct enum_display_names<ui_function_language> {
    constexpr static std::string_view kNames[] = { "C#", "Lua", "OCMD" };
  };

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DESCRIBED_ENUMS_HPP
