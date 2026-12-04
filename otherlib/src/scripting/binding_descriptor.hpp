/**
 * \file scripting/binding_descriptor.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_BINDING_DESCRIPTOR_HPP
#define OTHERLIB_SCRIPTING_BINDING_DESCRIPTOR_HPP

#include <cstdint>
#include <string>
#include <string_view>

#include <refl/refl.hpp>

#include "core/defines.hpp"
#include "core/profiler.hpp"
#include "serialization/reflection.hpp"

#include "object/component_needs.hpp"
#include "scene/scene.hpp"

#include "scripting/described_enums.hpp"
#include "scripting/enum_description.hpp"

#include "asset/asset.hpp"

namespace other {

  class scene;
  class driver;
  struct scene_object;

  struct field_binding_descriptor {
    uint64_t field_id = 0;

    std::string name;
    std::string display_name;

    value_type type = value_type::EMPTY_TYPE;

    size_t size = 0;
    size_t offset = 0;
    uint8_t flags = 0;

    using read_fn_t = bool (*)(const void* comp, void* out_val);
    using write_fn_t = bool (*)(void* comp, const void* in_val);
    read_fn_t read_fn = nullptr;
    write_fn_t write_fn = nullptr;

    /// -- what the field is beyond its bytes, for whoever shows it or reaches it by its
    ///  name. the typed getters and setters above read none of it

    /// what it is called where it is shown: the display name, or one made from its name
    std::string label;
    std::string tooltip;
    /// it is shown and not changed
    bool read_only = false;
    bool has_range = false;
    double range_min = 0.0;
    double range_max = 0.0;
    bool is_color = false;
    /// the kind of asset its number is the id of; EMPTY for a number that is no asset
    asset::type asset_kind = asset::EMPTY;
    /// its text is the name of an object of the scene
    bool names_object = false;
    /// its number is a mask of the project's physics layers
    bool is_layer_mask = false;
    /// the enum it is of, or that its number is said to be one of; null for neither
    const enum_description* enumeration = nullptr;

    /// a struct: its own fields, each placed from the start of the struct
    ostd::vector<field_binding_descriptor> fields;

    /// a list: what one of it is, and how it is counted, reached, lengthened and
    ///  shortened. list is where the field is; at and insert give where the one at an
    ///  index is, or null past the end
    bool is_list = false;
    ostd::vector<field_binding_descriptor> element;
    size_t (*list_size_fn)(const void* list) = nullptr;
    void* (*list_at_fn)(void* list, size_t index) = nullptr;
    void* (*list_insert_fn)(void* list, size_t index) = nullptr;
    bool (*list_erase_fn)(void* list, size_t index) = nullptr;

    /// where the field is, from where what it is a field of is
    void* address_in(void* owner) const { return static_cast<uint8_t*>(owner) + offset; }
    const void* address_in(const void* owner) const { return static_cast<const uint8_t*>(owner) + offset; }
    const field_binding_descriptor* find_field(const std::string_view field_name) const;
  };

  struct method_binding_descriptor {
    uint64_t method_id = 0;

    std::string name;
    std::string display_name;

    value_type return_type = value_type::EMPTY_TYPE;
    ostd::vector<reflection_data::member::param_desc> param_types;

    using invoke_fn_t = bool (*)(void* comp, const void** params, void* out_return);
    invoke_fn_t invoke_fn = nullptr;
  };

  struct component_binding_descriptor {
    uint64_t component_id = 0;
    std::string name;
    /// what an inspector calls it
    std::string display_name;
    /// false for what every object has and keeps: its transform, its scripts
    bool removable = true;
    /// the colour its section's header has in an inspector. the theme's own value, so a
    ///  theme loaded later is the one shown
    const glm::vec4* color = nullptr;
    ostd::vector<field_binding_descriptor> fields;
    ostd::vector<method_binding_descriptor> methods;

    using try_get_fn_t = void* (*)(void* scene, uint64_t object_id);
    using add_fn_t = void* (*)(void* scene, uint64_t object_id);
    using remove_fn_t = bool (*)(void* scene, uint64_t object_id);
    using has_fn_t = bool (*)(void* scene, uint64_t object_id);

    try_get_fn_t try_get_fn = nullptr;
    add_fn_t add_fn = nullptr;
    remove_fn_t remove_fn = nullptr;
    has_fn_t has_fn = nullptr;

    /// the components it cannot do without on its object, by their ids, and what it does
    ///  to them once it and they are there. honoured where a script or the editor adds
    ///  and takes off a component
    ostd::vector<uint64_t> needs;
    void (*set_up_fn)(void* scene, uint64_t object_id) = nullptr;

    const field_binding_descriptor* find_field(uint64_t id) const;
    const field_binding_descriptor* find_field(const std::string_view name) const;
    const method_binding_descriptor* find_method(uint64_t id) const;
  };

  struct service_binding_descriptor {
    uint64_t service_id = 0;
    std::string name;
    ostd::vector<method_binding_descriptor> methods;

    const method_binding_descriptor* find_method(uint64_t id) const;
  };

  template <typename CT, typename MT>
  field_binding_descriptor make_field_descriptor(MT member);

  namespace detail {

    /// "anchor_min" as it is shown: "Anchor Min"
    std::string label_from_field_name(const std::string_view name);

    /// a rotation is one value, though its four numbers are reflected
    template <typename V>
    concept described_struct = reflected_type<V> && !is_linear_algebra_type<V> && !std::same_as<V, glm::quat> && !std::is_enum_v<V> && !is_string_type<V>;

    template <typename V>
    concept described_list = !is_string_type<V> && requires(V& list, const V& read, size_t at) {
      typename V::value_type;
      { read.size() } -> std::convertible_to<size_t>;
      { list[at] } -> std::same_as<typename V::value_type&>;
      list.insert(list.begin(), typename V::value_type{});
      list.erase(list.begin());
    };

    template <typename V>
    value_type described_value_type() {
      if constexpr (std::is_enum_v<V>) {
        return get_value_type<std::underlying_type_t<V>>();
      } else {
        return get_value_type<V>();
      }
    }

    /// what a value's type says of it, whatever it is a field of: an enum's values, a
    ///  struct's fields, what a list is a list of
    template <typename V>
    void describe_value(field_binding_descriptor& fd) {
      if constexpr (std::is_enum_v<V>) {
        fd.enumeration = &describe_enum<V>();
      } else if constexpr (described_struct<V>) {
        refl::util::for_each(refl::reflect<V>().members, [&](auto member) {
          if constexpr (!refl::descriptor::is_function(member)) {
            if constexpr (refl::descriptor::has_attribute<attr::serializable>(member) && !refl::descriptor::has_attribute<attr::native_only>(member)) {
              fd.fields.push_back(make_field_descriptor<V, decltype(member)>(member));
            }
          }
        });
      } else if constexpr (described_list<V>) {
        using element_t = typename V::value_type;
        fd.is_list = true;
        field_binding_descriptor one;
        one.type = described_value_type<element_t>();
        one.size = sizeof(element_t);
        describe_value<element_t>(one);
        fd.element.push_back(std::move(one));

        fd.list_size_fn = +[](const void* list) -> size_t {
          return static_cast<const V*>(list)->size();
        };
        fd.list_at_fn = +[](void* list, size_t index) -> void* {
          V& typed = *static_cast<V*>(list);
          return index < typed.size() ? static_cast<void*>(&typed[index]) : nullptr;
        };
        fd.list_insert_fn = +[](void* list, size_t index) -> void* {
          V& typed = *static_cast<V*>(list);
          if (index > typed.size()) {
            return nullptr;
          }
          typed.insert(typed.begin() + static_cast<std::ptrdiff_t>(index), element_t{});
          return static_cast<void*>(&typed[index]);
        };
        fd.list_erase_fn = +[](void* list, size_t index) -> bool {
          V& typed = *static_cast<V*>(list);
          if (index >= typed.size()) {
            return false;
          }
          typed.erase(typed.begin() + static_cast<std::ptrdiff_t>(index));
          return true;
        };
      }
    }

  }  // namespace detail

  template <typename CT, typename MT>
  field_binding_descriptor make_field_descriptor(MT member) {
    using field_t = std::remove_cvref_t<decltype(member(std::declval<CT&>()))>;

    field_binding_descriptor fd;
    fd.field_id = FNV(std::string{ member.name });
    fd.name = std::string{ member.name };
    /// an enum is told as the number under it: a script reads that as an enum of its own
    if constexpr (std::is_enum_v<field_t>) {
      fd.type = get_value_type<std::underlying_type_t<field_t>>();
    } else {
      fd.type = get_value_type<field_t>();
    }
    fd.size = sizeof(field_t);
    fd.offset = reinterpret_cast<size_t>(&(static_cast<CT*>(nullptr)->*member.pointer));

    if constexpr (refl::descriptor::has_attribute<attr::serializable>(member)) {
      const auto& ser = refl::descriptor::get_attribute<attr::serializable>(member);
      if (!ser.display_name.empty()) {
        fd.display_name = std::string{ ser.display_name };
      }
      fd.read_only = !ser.editable;
    }
    fd.label = fd.display_name.empty() ? detail::label_from_field_name(fd.name) : fd.display_name;
    if constexpr (refl::descriptor::has_attribute<attr::tooltip>(member)) {
      fd.tooltip = std::string{ refl::descriptor::get_attribute<attr::tooltip>(member).text };
    }
    if constexpr (refl::descriptor::has_attribute<attr::clamp>(member)) {
      const auto& range = refl::descriptor::get_attribute<attr::clamp>(member);
      fd.has_range = true;
      fd.range_min = static_cast<double>(range.min);
      fd.range_max = static_cast<double>(range.max);
    }
    if constexpr (refl::descriptor::has_attribute<attr::color>(member)) {
      fd.is_color = true;
    }
    if constexpr (refl::descriptor::has_attribute<attr::asset_identifier_field>(member)) {
      fd.asset_kind = refl::descriptor::get_attribute<attr::asset_identifier_field>(member).asset_type;
    }
    if constexpr (refl::descriptor::has_attribute<attr::object_name>(member)) {
      fd.names_object = true;
    }
    if constexpr (refl::descriptor::has_attribute<attr::layer_mask>(member)) {
      fd.is_layer_mask = true;
    }
    if constexpr (refl::descriptor::has_attribute<attr::enum_of>(member)) {
      using said_t = std::remove_cvref_t<decltype(refl::descriptor::get_attribute<attr::enum_of>(member))>;
      fd.enumeration = &describe_enum<typename said_t::enum_type>();
    }
    detail::describe_value<field_t>(fd);

    fd.read_fn = +[](const void* comp, void* out) -> bool {
      OTHER_ASSERT(comp != nullptr, "Component pointer is null");
      OTHER_ASSERT(out != nullptr, "Output pointer is null");

      const auto* typed = static_cast<const CT*>(comp);
      field_t CT::* ptr = MT::pointer;
      *static_cast<field_t*>(out) = typed->*ptr;
      return true;
    };

    if (!(fd.flags & reflection_data::READ_ONLY)) {
      fd.write_fn = +[](void* comp, const void* in) -> bool {
        OTHER_ASSERT(comp != nullptr, "Component pointer is null");
        OTHER_ASSERT(in != nullptr, "Input pointer is null");

        auto* typed = static_cast<CT*>(comp);
        field_t CT::* ptr = MT::pointer;
        typed->*ptr = *static_cast<const field_t*>(in);
        return true;
      };
    }

    return fd;
  }

  template <typename CT>
    requires reflected_type<CT>
  component_binding_descriptor make_component_descriptor(const std::string_view name) {
    PROFILE_SECTION("make_component_descriptor");
    component_binding_descriptor desc;
    desc.component_id = FNV(name);
    desc.name = std::string{ name };

    refl::util::for_each(refl::reflect<CT>().members, [&](auto member) {
      if constexpr (!refl::descriptor::is_function(member)) {
        constexpr bool is_native_only = refl::descriptor::has_attribute<attr::native_only>(member);
        if constexpr (is_native_only) {
          // skip native-only members
          return;
        }

        constexpr bool is_serializable = refl::descriptor::has_attribute<attr::serializable>(member);
        if constexpr (is_serializable) {
          desc.fields.push_back(make_field_descriptor<CT, decltype(member)>(member));
        }
      }
    });

    return desc;
  }

  template <typename CT>
  void set_ecs_lifecycle(component_binding_descriptor& desc) {
    desc.try_get_fn = +[](void* s, uint64_t id) -> void* {
      OTHER_ASSERT(s != nullptr, "Scene pointer is null");
      scene* scene_ptr = static_cast<scene*>(s);
      return static_cast<void*>(scene_ptr->try_get_component<CT>(id));
    };
    desc.add_fn = +[](void* s, uint64_t id) -> void* {
      OTHER_ASSERT(s != nullptr, "Scene pointer is null");
      scene* scene_ptr = static_cast<scene*>(s);
      if (scene_ptr->has_component<CT>(id)) {
        return static_cast<void*>(scene_ptr->try_get_component<CT>(id));
      } else {
        return static_cast<void*>(&scene_ptr->add_component<CT>(id));
      }
    };
    desc.remove_fn = +[](void* s, uint64_t id) -> bool {
      OTHER_ASSERT(s != nullptr, "Scene pointer is null");
      scene* scene_ptr = static_cast<scene*>(s);
      if (scene_ptr->has_component<CT>(id)) {
        scene_ptr->remove_component<CT>(id);
        return true;
      } else {
        return false;
      }
    };
    desc.has_fn = +[](void* s, uint64_t id) -> bool {
      OTHER_ASSERT(s != nullptr, "Scene pointer is null");
      scene* scene_ptr = static_cast<scene*>(s);
      return scene_ptr->has_component<CT>(id);
    };
  }

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_BINDING_DESCRIPTOR_HPP