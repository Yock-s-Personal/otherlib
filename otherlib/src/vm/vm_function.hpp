/**
 * \file vm/vm_function.hpp
 * a row of a device's table: what a function takes and gives, said in values, and the one
 * function under it. a program's registers and Lua's stack are each read into those values
 **/
#ifndef OTHERLIB_VM_VM_FUNCTION_HPP
#define OTHERLIB_VM_VM_FUNCTION_HPP

#include <span>

#include "data-structures/std_container.hpp"

#include "vm/vm_error.hpp"

namespace other {

  class driver;
  class command_device;
  struct other_command_device;

  enum side_effect_flag : uint8_t {
    VM_SE_PURE = 0,
    VM_SE_READS_HOST = 1 << 0,
    VM_SE_WRITES_HOST = 1 << 1,
    VM_SE_MAY_TRAP = 1 << 2,
    VM_SE_MAY_BLOCK = 1 << 3,          // more than ~1us
    VM_SE_ANYTHING_POSSIBLE = 1 << 4,  // impossible to tell what could happen
  };

  /// one named number of an enum
  struct enum_value_descriptor {
    std::string_view name;
    uint64_t value = 0;
  };

  /// numbers a device's functions take, by name: a script writes 'Log.DEBUG'
  struct enum_descriptor {
    std::string_view name;
    std::span<const enum_value_descriptor> values;
  };

  enum class device_value_kind : uint8_t {
    NOTHING,
    INTEGER,
    DECIMAL,
    BOOLEAN,
    TEXT,
    VEC2,
    VEC3,
    VEC4,
    QUAT,
    /// a scene object, by its id in the active scene. 0 is no object
    OBJECT,
    /// an asset, by its id. 0 is no asset
    ASSET,
    OBJECT_LIST,
    /// a fixed list of named values, each one of the kinds above but a text and a list:
    ///  the row's result says which (value_descriptor::shape)
    STRUCT,
    STRUCT_LIST,
  };

  std::string_view device_value_kind_name(device_value_kind kind);
  /// how many numbers a kind is: 2 to 4 for a vector and a quaternion, 0 for what is one value
  constexpr size_t device_value_parts(const device_value_kind kind) {
    switch (kind) {
      case device_value_kind::VEC2: return 2;
      case device_value_kind::VEC3: return 3;
      case device_value_kind::VEC4:
      case device_value_kind::QUAT: return 4;
      default: return 0;
    }
  }

  struct device_value {
    device_value_kind kind = device_value_kind::NOTHING;
    /// INTEGER, BOOLEAN as 0 or 1, OBJECT and ASSET as the id
    int64_t integer = 0;
    double decimal = 0.0;
    /// VEC2, VEC3 and VEC4 as x y z w. QUAT as x y z w too
    float components[4] = {};
    /// a view: of the caller's text for an argument, of device_call::held_text for a result
    std::string_view text;
  };

  /// one call of a row. the reader fills host and arguments, the row's function the rest
  struct device_call {
    driver* host = nullptr;
    /// the device of the program that called. null when no program did: Lua
    other_command_device* program = nullptr;
    std::span<const device_value> arguments;

    device_value result;
    /// what the caller's flag gets. a row that could not do what it was asked says so here
    vm_error status = VM_OK;
    /// made only by a row that gives one: an empty one is not free in a debug build
    opt<std::string> held_text;
    opt<ostd::vector<natural_t>> objects;
    /// a struct's values in its shape's order; for a list of them, one struct's after another's
    opt<ostd::vector<device_value>> fields;

    int64_t integer(size_t index) const { return arguments[index].integer; }
    double decimal(size_t index) const { return arguments[index].decimal; }
    bool boolean(size_t index) const { return arguments[index].integer != 0; }
    std::string_view text(size_t index) const { return arguments[index].text; }
    natural_t id(size_t index) const { return static_cast<natural_t>(arguments[index].integer); }

    void give_integer(int64_t value) { result = { .kind = device_value_kind::INTEGER, .integer = value }; }
    void give_decimal(double value) { result = { .kind = device_value_kind::DECIMAL, .decimal = value }; }
    void give_boolean(bool value) { result = { .kind = device_value_kind::BOOLEAN, .integer = value ? 1 : 0 }; }
    void give_object(natural_t object) { result = { .kind = device_value_kind::OBJECT, .integer = static_cast<int64_t>(object) }; }
    void give_asset(natural_t asset) { result = { .kind = device_value_kind::ASSET, .integer = static_cast<int64_t>(asset) }; }
    void give_text(std::string value) {
      held_text = std::move(value);
      result = { .kind = device_value_kind::TEXT, .text = *held_text };
    }
    void give_objects(ostd::vector<natural_t> list) {
      objects = std::move(list);
      result = { .kind = device_value_kind::OBJECT_LIST };
    }
    void give_struct(ostd::vector<device_value> values) {
      fields = std::move(values);
      result = { .kind = device_value_kind::STRUCT };
    }
    void give_structs(ostd::vector<device_value> values) {
      fields = std::move(values);
      result = { .kind = device_value_kind::STRUCT_LIST };
    }
    void fail(vm_error error) { status = error; }
  };

  struct struct_descriptor;

  /// a parameter or a result of a row
  struct value_descriptor {
    device_value_kind kind = device_value_kind::NOTHING;
    std::string_view name;
    /// the enum whose values an INTEGER is one of, when it is one of those: "Log"
    std::string_view enum_name = {};
    /// what a STRUCT and each of a STRUCT_LIST is
    const struct_descriptor* shape = nullptr;
    /// a TEXT that is the name of a function of the program's own: a script writes it bare
    bool names_function = false;
  };

  /// the values a row gives as one, by name: a script reads 'hit.point'
  struct struct_descriptor {
    std::string_view name;
    std::span<const value_descriptor> fields;

    /// how many 8-byte places a program keeps one in: a vector has one for each number
    constexpr size_t places() const {
      size_t count = 0;
      for (const value_descriptor& field : fields) {
        count += std::max<size_t>(device_value_parts(field.kind), 1);
      }
      return count;
    }
  };

  using device_function = void (*)(command_device& self, device_call& call);

  struct function_descriptor {
    uint8_t id;
    std::string_view name;
    std::span<const value_descriptor> params;
    value_descriptor returns;
    device_function run = nullptr;
    uint8_t side_effects = VM_SE_PURE;
    /// only a running program can mean it ('core yield'): no other caller is given it
    bool program_only = false;
  };

}  // namespace other

#endif  // OTHERLIB_VM_VM_FUNCTION_HPP
