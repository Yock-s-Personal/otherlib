/**
 * \file vm/devices/storage_device.cpp
 **/
#include "vm/devices/storage_device.hpp"

#include <glm/glm.hpp>

#include "scripting/script_storage.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using sd = storage_device;

    /// a name that is none is the caller's mistake; anything else that stopped a write is
    ///  the folder's, and is in the log
    void fail_write(device_call& call, const std::string_view name) {
      call.fail(script_storage::is_name(name) ? VM_DEVICE_UNAVAILABLE : VM_BAD_ARGUMENT);
    }

    void has(command_device&, device_call& call) {
      call.give_boolean(script_storage::has(call.text(0), call.text(1)));
    }

    void get_int(command_device&, device_call& call) {
      call.give_integer(script_storage::get_integer(call.text(0), call.text(1), call.integer(2)));
    }

    void set_int(command_device&, device_call& call) {
      if (!script_storage::set_integer(call.text(0), call.text(1), call.integer(2))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void get_float(command_device&, device_call& call) {
      call.give_decimal(script_storage::get_decimal(call.text(0), call.text(1), call.decimal(2)));
    }

    void set_float(command_device&, device_call& call) {
      if (!script_storage::set_decimal(call.text(0), call.text(1), call.decimal(2))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void get_bool(command_device&, device_call& call) {
      call.give_boolean(script_storage::get_boolean(call.text(0), call.text(1), call.boolean(2)));
    }

    void set_bool(command_device&, device_call& call) {
      if (!script_storage::set_boolean(call.text(0), call.text(1), call.boolean(2))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void get_text(command_device&, device_call& call) {
      call.give_text(script_storage::get_text(call.text(0), call.text(1), call.text(2)));
    }

    void set_text(command_device&, device_call& call) {
      if (!script_storage::set_text(call.text(0), call.text(1), call.text(2))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    template <size_t Parts>
    void get_vector(command_device&, device_call& call) {
      const float* otherwise = call.arguments[2].components;
      const glm::vec4 read = script_storage::get_vector(call.text(0), call.text(1), { otherwise[0], otherwise[1], otherwise[2], otherwise[3] }, Parts);
      call.result = { .kind = Parts == 2 ? dk::VEC2 : Parts == 3 ? dk::VEC3 :
                                                                   dk::VEC4 };
      for (size_t i = 0; i < Parts; ++i) {
        call.result.components[i] = read[static_cast<glm::length_t>(i)];
      }
    }

    template <size_t Parts>
    void set_vector(command_device&, device_call& call) {
      const float* value = call.arguments[2].components;
      glm::vec4 given = { 0.f, 0.f, 0.f, 0.f };
      for (size_t i = 0; i < Parts; ++i) {
        given[static_cast<glm::length_t>(i)] = value[i];
      }
      if (!script_storage::set_vector(call.text(0), call.text(1), given, Parts)) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void remove(command_device&, device_call& call) {
      call.give_boolean(script_storage::remove(call.text(0), call.text(1)));
    }

    void clear(command_device&, device_call& call) {
      if (!script_storage::clear(call.text(0))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void save(command_device&, device_call& call) {
      if (!script_storage::save(call.text(0))) {
        fail_write(call, call.text(0));
      }
    }

    void save_all(command_device&, device_call& call) {
      if (!script_storage::save_all()) {
        call.fail(VM_DEVICE_UNAVAILABLE);
      }
    }

    void read_text(command_device&, device_call& call) {
      opt<std::string> contents = script_storage::read_file(call.text(0));
      if (!contents.has_value()) {
        call.fail(VM_BAD_ARGUMENT);
      }
      call.give_text(contents.has_value() ? std::move(*contents) : std::string{});
    }

    void write_text(command_device&, device_call& call) {
      if (!script_storage::write_file(call.text(0), call.text(1))) {
        fail_write(call, call.text(0));
      }
    }

    void has_file(command_device&, device_call& call) {
      call.give_boolean(script_storage::has_file(call.text(0)));
    }

    void delete_file(command_device&, device_call& call) {
      call.give_boolean(script_storage::delete_file(call.text(0)));
    }

    void folder(command_device&, device_call& call) {
      call.give_text(script_storage::folder().generic_string());
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kFlag = { dk::BOOLEAN, "flag" };
    constexpr value_descriptor kText = { dk::TEXT, "text" };

    // clang-format off
    #define OTHER_STORAGE_VALUE { dk::TEXT, "store" }, { dk::TEXT, "key" }
    constexpr value_descriptor kValue[] =      { OTHER_STORAGE_VALUE };
    constexpr value_descriptor kGetInt[] =     { OTHER_STORAGE_VALUE, { dk::INTEGER, "otherwise" } };
    constexpr value_descriptor kSetInt[] =     { OTHER_STORAGE_VALUE, { dk::INTEGER, "value" } };
    constexpr value_descriptor kGetFloat[] =   { OTHER_STORAGE_VALUE, { dk::DECIMAL, "otherwise" } };
    constexpr value_descriptor kSetFloat[] =   { OTHER_STORAGE_VALUE, { dk::DECIMAL, "value" } };
    constexpr value_descriptor kGetBool[] =    { OTHER_STORAGE_VALUE, { dk::BOOLEAN, "otherwise" } };
    constexpr value_descriptor kSetBool[] =    { OTHER_STORAGE_VALUE, { dk::BOOLEAN, "value" } };
    constexpr value_descriptor kGetText[] =    { OTHER_STORAGE_VALUE, { dk::TEXT, "otherwise" } };
    constexpr value_descriptor kSetText[] =    { OTHER_STORAGE_VALUE, { dk::TEXT, "value" } };
    constexpr value_descriptor kGetVec2[] =    { OTHER_STORAGE_VALUE, { dk::VEC2, "otherwise" } };
    constexpr value_descriptor kSetVec2[] =    { OTHER_STORAGE_VALUE, { dk::VEC2, "value" } };
    constexpr value_descriptor kGetVec3[] =    { OTHER_STORAGE_VALUE, { dk::VEC3, "otherwise" } };
    constexpr value_descriptor kSetVec3[] =    { OTHER_STORAGE_VALUE, { dk::VEC3, "value" } };
    constexpr value_descriptor kGetVec4[] =    { OTHER_STORAGE_VALUE, { dk::VEC4, "otherwise" } };
    constexpr value_descriptor kSetVec4[] =    { OTHER_STORAGE_VALUE, { dk::VEC4, "value" } };
    #undef OTHER_STORAGE_VALUE
    constexpr value_descriptor kStore[] =      { { dk::TEXT, "store" } };
    constexpr value_descriptor kFile[] =       { { dk::TEXT, "name" } };
    constexpr value_descriptor kFileText[] =   { { dk::TEXT, "name" }, { dk::TEXT, "text" } };

    constexpr function_descriptor kFunctions[] = {
      { sd::HAS,         "has",         kValue,    kFlag,                     &has,            VM_SE_READS_HOST },
      { sd::GET_INT,     "get_int",     kGetInt,   { dk::INTEGER, "value" },  &get_int,        VM_SE_READS_HOST },
      { sd::SET_INT,     "set_int",     kSetInt,   kNothing,                  &set_int,        VM_SE_WRITES_HOST },
      { sd::GET_FLOAT,   "get_float",   kGetFloat, { dk::DECIMAL, "value" },  &get_float,      VM_SE_READS_HOST },
      { sd::SET_FLOAT,   "set_float",   kSetFloat, kNothing,                  &set_float,      VM_SE_WRITES_HOST },
      { sd::GET_BOOL,    "get_bool",    kGetBool,  { dk::BOOLEAN, "value" },  &get_bool,       VM_SE_READS_HOST },
      { sd::SET_BOOL,    "set_bool",    kSetBool,  kNothing,                  &set_bool,       VM_SE_WRITES_HOST },
      { sd::GET_TEXT,    "get_text",    kGetText,  { dk::TEXT, "value" },     &get_text,       VM_SE_READS_HOST },
      { sd::SET_TEXT,    "set_text",    kSetText,  kNothing,                  &set_text,       VM_SE_WRITES_HOST },
      { sd::GET_VEC2,    "get_vec2",    kGetVec2,  { dk::VEC2, "value" },     &get_vector<2>,  VM_SE_READS_HOST },
      { sd::SET_VEC2,    "set_vec2",    kSetVec2,  kNothing,                  &set_vector<2>,  VM_SE_WRITES_HOST },
      { sd::GET_VEC3,    "get_vec3",    kGetVec3,  { dk::VEC3, "value" },     &get_vector<3>,  VM_SE_READS_HOST },
      { sd::SET_VEC3,    "set_vec3",    kSetVec3,  kNothing,                  &set_vector<3>,  VM_SE_WRITES_HOST },
      { sd::GET_VEC4,    "get_vec4",    kGetVec4,  { dk::VEC4, "value" },     &get_vector<4>,  VM_SE_READS_HOST },
      { sd::SET_VEC4,    "set_vec4",    kSetVec4,  kNothing,                  &set_vector<4>,  VM_SE_WRITES_HOST },
      { sd::REMOVE,      "remove",      kValue,    kFlag,                     &remove,         VM_SE_WRITES_HOST },
      { sd::CLEAR,       "empty",       kStore,    kNothing,                  &clear,          VM_SE_WRITES_HOST },
      { sd::SAVE,        "save",        kStore,    kNothing,                  &save,           VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { sd::SAVE_ALL,    "save_all",    {},        kNothing,                  &save_all,       VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { sd::READ_TEXT,   "read_text",   kFile,     kText,                     &read_text,      VM_SE_READS_HOST | VM_SE_MAY_BLOCK },
      { sd::WRITE_TEXT,  "write_text",  kFileText, kNothing,                  &write_text,     VM_SE_WRITES_HOST | VM_SE_MAY_BLOCK },
      { sd::HAS_FILE,    "has_file",    kFile,     kFlag,                     &has_file,       VM_SE_READS_HOST },
      { sd::DELETE_FILE, "delete_file", kFile,     kFlag,                     &delete_file,    VM_SE_WRITES_HOST },
      { sd::FOLDER,      "folder",      {},        kText,                     &folder,         VM_SE_READS_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> storage_device::functions() const {
    return kFunctions;
  }

}  // namespace other
