/**
 * \file scripting/binding_descriptor.cpp
 **/
#include "scripting/binding_descriptor.hpp"

#include <cctype>

namespace other {

  namespace detail {

    std::string label_from_field_name(const std::string_view name) {
      std::string label;
      bool begins_word = true;
      for (const char letter : name) {
        if (letter == '_') {
          begins_word = true;
          continue;
        }
        if (begins_word && !label.empty()) {
          label += ' ';
        }
        label += begins_word ? static_cast<char>(std::toupper(static_cast<unsigned char>(letter))) : letter;
        begins_word = false;
      }
      return label;
    }

  }  // namespace detail

  const field_binding_descriptor* field_binding_descriptor::find_field(const std::string_view field_name) const {
    for (const auto& f : fields) {
      if (f.name == field_name) {
        return &f;
      }
    }
    return nullptr;
  }

  const field_binding_descriptor* component_binding_descriptor::find_field(uint64_t id) const {
    for (const auto& f : fields) {
      if (f.field_id == id) return &f;
    }
    return nullptr;
  }

  const field_binding_descriptor* component_binding_descriptor::find_field(const std::string_view name) const {
    for (const auto& f : fields) {
      if (f.name == name) return &f;
    }
    return nullptr;
  }

  const method_binding_descriptor* component_binding_descriptor::find_method(uint64_t id) const {
    for (const auto& m : methods) {
      if (m.method_id == id) return &m;
    }
    return nullptr;
  }

  const method_binding_descriptor* service_binding_descriptor::find_method(uint64_t id) const {
    for (const auto& m : methods) {
      if (m.method_id == id) return &m;
    }
    return nullptr;
  }

}  // namespace other