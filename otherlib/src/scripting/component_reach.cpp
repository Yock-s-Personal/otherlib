/**
 * \file scripting/component_reach.cpp
 **/
#include "scripting/component_reach.hpp"

#include <algorithm>
#include <cctype>

#include "scripting/other_abi.hpp"

namespace other {
  namespace component_reach {
    namespace {

      constexpr std::string_view kComponentSuffix = "_component";

      std::string with_underscores(const std::string_view written) {
        std::string spelled{ written };
        std::ranges::replace(spelled, '-', '_');
        return spelled;
      }

      /// the first enum of that name among the fields, and what is inside them
      const enum_description* enum_among(const ostd::vector<field_binding_descriptor>& fields, const std::string_view script_name) {
        for (const field_binding_descriptor& field : fields) {
          if (field.enumeration != nullptr && type_name(field.enumeration->name) == script_name) {
            return field.enumeration;
          }
          if (const enum_description* inside = enum_among(field.fields, script_name); inside != nullptr) {
            return inside;
          }
          if (const enum_description* of_one = enum_among(field.element, script_name); of_one != nullptr) {
            return of_one;
          }
        }
        return nullptr;
      }

      std::string names_of(const ostd::vector<field_binding_descriptor>& fields) {
        std::string result;
        for (const field_binding_descriptor& field : fields) {
          result += std::format("{}{}", result.empty() ? "" : ", ", field.name);
        }
        return result;
      }

      /// the field under a struct that the number names. outer is the struct, placed, and
      ///  outer_id the number of the way down to it
      opt<field_path> path_inside(const field_binding_descriptor& outer, const field_path& placed, const uint64_t outer_id, const uint64_t wanted) {
        if (outer.is_list) {
          return std::nullopt;
        }
        for (const field_binding_descriptor& inner : outer.fields) {
          const uint64_t id = path_id(outer_id, inner.field_id);
          const field_path here = { .field = &inner, .offset = placed.offset + inner.offset, .read_only = placed.read_only || inner.read_only };
          if (id == wanted) {
            return here;
          }
          if (opt<field_path> deeper = path_inside(inner, here, id, wanted); deeper.has_value()) {
            return deeper;
          }
        }
        return std::nullopt;
      }

    }  // namespace

    std::string type_name(const std::string_view code_name) {
      std::string name;
      bool upper = true;
      for (const char c : code_name) {
        if (c == '_' || c == '-') {
          upper = true;
          continue;
        }
        name += upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
        upper = false;
      }
      return name;
    }

    const component_binding_descriptor* find_component(const std::string_view written) {
      if (written.empty()) {
        return nullptr;
      }
      const std::string spelled = with_underscores(written);
      const binding_registry& registry = abi::oe_get_registry();
      if (const component_binding_descriptor* found = registry.find_component(std::string_view{ spelled }); found != nullptr) {
        return found;
      }
      return registry.find_component(std::string_view{ std::format("{}{}", spelled, kComponentSuffix) });
    }

    const field_binding_descriptor* find_field(const component_binding_descriptor& component, const std::string_view written) {
      return component.find_field(std::string_view{ with_underscores(written) });
    }

    const field_binding_descriptor* find_field(const field_binding_descriptor& inside, const std::string_view written) {
      return inside.find_field(std::string_view{ with_underscores(written) });
    }

    std::string list_fields(const component_binding_descriptor& component) {
      return names_of(component.fields);
    }

    std::string list_fields(const field_binding_descriptor& inside) {
      return names_of(inside.fields);
    }

    opt<field_path> find_path(const component_binding_descriptor& component, const uint64_t id) {
      if (const field_binding_descriptor* own = component.find_field(id); own != nullptr) {
        return field_path{ .field = own, .offset = own->offset, .read_only = own->read_only };
      }
      for (const field_binding_descriptor& field : component.fields) {
        if (opt<field_path> found = path_inside(field, { .field = &field, .offset = field.offset, .read_only = field.read_only }, field.field_id, id); found.has_value()) {
          return found;
        }
      }
      return std::nullopt;
    }

    const script_enum_value* script_enum::find(const std::string_view value_name) const {
      const auto found = std::ranges::find(values, value_name, &script_enum_value::name);
      return found != values.end() ? &*found : nullptr;
    }

    script_enum enum_for_scripts(const enum_description& described) {
      ostd::vector<std::string_view> names;
      for (const enum_value_description& value : described.values) {
        names.push_back(value.name);
      }
      const size_t shared = detail::shared_enum_prefix(names);

      script_enum made = { .name = type_name(described.name), .described = &described };
      for (const enum_value_description& value : described.values) {
        if (value.listed) {
          made.values.push_back({ .name = value.name.substr(std::min(shared, value.name.size())), .number = value.value });
        }
      }
      return made;
    }

    opt<script_enum> find_enum(const std::string_view script_name) {
      const binding_registry& registry = abi::oe_get_registry();
      for (const uint64_t id : registry.get_component_order()) {
        const component_binding_descriptor* component = registry.find_component(id);
        if (component == nullptr) {
          continue;
        }
        if (const enum_description* found = enum_among(component->fields, script_name); found != nullptr) {
          return enum_for_scripts(*found);
        }
      }
      return std::nullopt;
    }

  }  // namespace component_reach
}  // namespace other
