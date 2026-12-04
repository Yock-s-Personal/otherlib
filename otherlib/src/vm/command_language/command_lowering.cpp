/**
 * \file vm/command_language/command_lowering.cpp
 **/
#include "vm/command_language/command_lowering.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <ranges>

#include "core/profiler.hpp"

#include "scripting/component_fields.hpp"
#include "scripting/component_reach.hpp"
#include "scripting/other_abi.hpp"
#include "vm/command_bus.hpp"
#include "vm/command_language/command_assets.hpp"
#include "vm/device_utils.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/diagnostics/ocmd_errors.hpp"
#include "vm/hooks.hpp"

namespace other {
  namespace {

    /// r0 to r7 carry arguments and rf the result, as for a syscall. r8 to rd hold the pieces of
    ///  the expression being worked out, and re is free inside any one step
    constexpr uint8_t kFirstTemp = 8;
    constexpr uint8_t kTempCount = 6;
    constexpr size_t kMaxArguments = 8;
    /// a text value is its length above this bit and its address below it
    constexpr uint64_t kTextLengthShift = detail::kTextLengthShift;
    constexpr std::string_view kKindWords = "int, float, bool, text, asset, object, vec2, vec3, vec4, quat";
    constexpr std::array<std::string_view, 4> kPartNames = { "x", "y", "z", "w" };
    constexpr std::array<std::string_view, 5> kPartLists = { "", "", "x and y", "x, y and z", "x, y, z and w" };

    std::string reg(const size_t index) {
      return std::format("r{:x}", index);
    }

    /// how many numbers a kind is: 0 for what is one value
    constexpr size_t parts_of(const command_kind kind) {
      switch (kind) {
        case CMD_KIND_VEC2: return 2;
        case CMD_KIND_VEC3: return 3;
        case CMD_KIND_VEC4:
        case CMD_KIND_QUAT: return 4;
        default: return 0;
      }
    }

    /// yes and no count as 1 and 0, as they always have
    constexpr bool is_number(const command_kind kind) {
      return kind == CMD_KIND_WHOLE || kind == CMD_KIND_FLOAT || kind == CMD_KIND_BOOL;
    }

    /// whether a value of one kind can go where another is taken. a value whose kind was never
    ///  said is a whole number, so a whole number goes where a text, an object or an asset does
    ///  and they go where it does. a float is made whole only by asking
    constexpr bool fits(const command_kind have, const command_kind want) {
      if (have == CMD_KIND_NOTHING || want == CMD_KIND_NOTHING) {
        return false;
      }
      /// a struct is kept and read by its names, and is no value to anything else
      if (have == CMD_KIND_STRUCT || want == CMD_KIND_STRUCT) {
        return false;
      }
      if (parts_of(have) != 0 || parts_of(want) != 0) {
        return have == want;
      }
      switch (want) {
        case CMD_KIND_FLOAT: return have == CMD_KIND_FLOAT || have == CMD_KIND_WHOLE;
        case CMD_KIND_WHOLE:
        case CMD_KIND_BOOL: return have != CMD_KIND_FLOAT;
        default: return have == want || have == CMD_KIND_WHOLE;
      }
    }

    /// none for a kind a program has no way to hold
    opt<command_kind> kind_of_device(const device_value_kind kind) {
      switch (kind) {
        case device_value_kind::NOTHING: return CMD_KIND_NOTHING;
        case device_value_kind::INTEGER: return CMD_KIND_WHOLE;
        case device_value_kind::DECIMAL: return CMD_KIND_FLOAT;
        case device_value_kind::BOOLEAN: return CMD_KIND_BOOL;
        case device_value_kind::TEXT: return CMD_KIND_TEXT;
        case device_value_kind::VEC2: return CMD_KIND_VEC2;
        case device_value_kind::VEC3: return CMD_KIND_VEC3;
        case device_value_kind::VEC4: return CMD_KIND_VEC4;
        case device_value_kind::QUAT: return CMD_KIND_QUAT;
        case device_value_kind::OBJECT: return CMD_KIND_OBJECT;
        case device_value_kind::ASSET: return CMD_KIND_ASSET;
        case device_value_kind::STRUCT: return CMD_KIND_STRUCT;
        default: return std::nullopt;
      }
    }

    /// the kind a row takes a value of that kind as
    constexpr device_value_kind device_kind_of(const command_kind kind) {
      switch (kind) {
        case CMD_KIND_FLOAT: return device_value_kind::DECIMAL;
        case CMD_KIND_BOOL: return device_value_kind::BOOLEAN;
        case CMD_KIND_TEXT: return device_value_kind::TEXT;
        case CMD_KIND_OBJECT: return device_value_kind::OBJECT;
        case CMD_KIND_ASSET: return device_value_kind::ASSET;
        case CMD_KIND_VEC2: return device_value_kind::VEC2;
        case CMD_KIND_VEC3: return device_value_kind::VEC3;
        case CMD_KIND_VEC4: return device_value_kind::VEC4;
        case CMD_KIND_QUAT: return device_value_kind::QUAT;
        default: return device_value_kind::INTEGER;
      }
    }

    /// what a described field is to a script. none for a struct, a list, and what a
    ///  script has no value for
    opt<command_kind> kind_of_field(const behavior_field_kind kind) {
      switch (kind) {
        case behavior_field_kind::BOOL: return CMD_KIND_BOOL;
        case behavior_field_kind::INT32:
        case behavior_field_kind::UINT32:
        case behavior_field_kind::INT64:
        case behavior_field_kind::UINT64:
        case behavior_field_kind::ENUM: return CMD_KIND_WHOLE;
        case behavior_field_kind::FLOAT:
        case behavior_field_kind::DOUBLE: return CMD_KIND_FLOAT;
        case behavior_field_kind::TEXT: return CMD_KIND_TEXT;
        case behavior_field_kind::ASSET: return CMD_KIND_ASSET;
        case behavior_field_kind::OBJECT: return CMD_KIND_OBJECT;
        case behavior_field_kind::VEC2: return CMD_KIND_VEC2;
        case behavior_field_kind::VEC3: return CMD_KIND_VEC3;
        case behavior_field_kind::VEC4: return CMD_KIND_VEC4;
        case behavior_field_kind::QUAT: return CMD_KIND_QUAT;
        default: return std::nullopt;
      }
    }

    /// which of the component device's rows reads and writes a kind: 'get_float'
    constexpr std::string_view field_row(const command_kind kind) {
      switch (kind) {
        case CMD_KIND_FLOAT: return "float";
        case CMD_KIND_TEXT: return "text";
        case CMD_KIND_VEC2: return "vec2";
        case CMD_KIND_VEC3: return "vec3";
        case CMD_KIND_VEC4: return "vec4";
        case CMD_KIND_QUAT: return "quat";
        default: return "int";
      }
    }

    /// the field of one of a vector's numbers
    std::string part(const std::string_view place, const size_t index) {
      return std::format("p{}_{}", index, place);
    }

    /// the name the fields of one of a struct's values share
    std::string value_place(const std::string_view place, const std::string_view name) {
      return std::format("{}_{}", place, name);
    }

    /// how many fields one of a struct's values is in
    constexpr size_t places_of(const value_descriptor& value) {
      return std::max<size_t>(device_value_parts(value.kind), 1);
    }

    std::string_view op_text(const command_token_type op) {
      switch (op) {
        case CMD_TOKEN_PLUS: return "+";
        case CMD_TOKEN_MINUS: return "-";
        case CMD_TOKEN_STAR: return "*";
        case CMD_TOKEN_SLASH: return "/";
        case CMD_TOKEN_PERCENT: return "%";
        case CMD_TOKEN_EQUAL_EQUAL: return "==";
        case CMD_TOKEN_BANG_EQUAL: return "!=";
        case CMD_TOKEN_LESS: return "<";
        case CMD_TOKEN_LESS_EQUAL: return "<=";
        case CMD_TOKEN_GREATER: return ">";
        case CMD_TOKEN_GREATER_EQUAL: return ">=";
        case CMD_TOKEN_AND_AND: return "&&";
        case CMD_TOKEN_OR_OR: return "||";
        case CMD_TOKEN_BANG: return "!";
        default: return "?";
      }
    }

    /// a number written out, with a '-' before it or not. value is the number either way
    struct number_literal {
      bool decimal = false;
      int64_t whole = 0;
      double value = 0.0;
    };

    opt<number_literal> literal_number(const command_expr& expr) {
      constexpr uint64_t kMost = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
      if (expr.kind == CMD_EXPR_DECIMAL) {
        return number_literal{ .decimal = true, .value = expr.decimal };
      }
      if (expr.kind == CMD_EXPR_INTEGER && expr.integer <= kMost) {
        return number_literal{ .whole = static_cast<int64_t>(expr.integer), .value = static_cast<double>(expr.integer) };
      }
      if (expr.kind != CMD_EXPR_UNARY || expr.op != CMD_TOKEN_MINUS) {
        return std::nullopt;
      }

      const command_expr& inner = expr.operands.front();
      if (inner.kind == CMD_EXPR_DECIMAL) {
        return number_literal{ .decimal = true, .value = -inner.decimal };
      }
      /// one more below zero than above it fits
      if (inner.kind == CMD_EXPR_INTEGER && inner.integer <= kMost + 1) {
        return number_literal{ .whole = static_cast<int64_t>(uint64_t{ 0 } - inner.integer), .value = -static_cast<double>(inner.integer) };
      }
      return std::nullopt;
    }

    /// the 64 bits a register and a field hold for it
    uint64_t bits_of(const number_literal& number, const bool as_decimal) {
      return as_decimal ? std::bit_cast<uint64_t>(number.value) : static_cast<uint64_t>(number.whole);
    }

    /// one value written out
    bool is_plain_literal(const command_expr& expr) {
      return expr.kind == CMD_EXPR_INTEGER || expr.kind == CMD_EXPR_STRING || expr.kind == CMD_EXPR_BOOL || expr.kind == CMD_EXPR_NULL || literal_number(expr).has_value();
    }

    bool is_vector_literal(const command_expr& expr) {
      return expr.kind == CMD_EXPR_VECTOR && std::ranges::all_of(expr.operands, [](const command_expr& number) { return literal_number(number).has_value(); });
    }

    /// what a 'let' outside every block is given with no code run. an edge is one too: it is
    ///  written out, and giving it to a variable runs nothing
    bool needs_no_code(const command_expr& expr) {
      return is_plain_literal(expr) || expr.kind == CMD_EXPR_EDGE || is_vector_literal(expr);
    }

    /// OASM reads a name made only of hex digits as a number and has keywords of its own, so no
    ///  script name reaches it bare: every generated name starts with a letter and '_'
    std::string sanitize(const std::string_view name) {
      std::string result{ name };
      for (char& c : result) {
        if (std::isalnum(static_cast<unsigned char>(c)) == 0 && c != '_' && c != '-') {
          c = '_';
        }
      }
      return result;
    }

    /// an OASM string cannot hold its own quote, a line break, or an escape; those go out as bytes
    std::string data_field_for_text(const std::string_view name, const std::string& text) {
      const bool plain = !text.empty() && std::ranges::all_of(text, [](const char c) { return c >= ' ' && c <= '~'; });
      if (plain && !text.contains('"')) {
        return std::format("  .{} : string = \"{}\"", name, text);
      }
      if (plain && !text.contains('\'')) {
        return std::format("  .{} : string = '{}'", name, text);
      }

      std::string bytes;
      for (const char c : text) {
        bytes += std::format("{:02x}", static_cast<uint8_t>(c));
      }
      /// an empty text still needs an address
      return std::format("  .{} : blob = 0x{}", name, bytes.empty() ? "00" : bytes);
    }

    /// a field of 64 bits. the assembler reads a number with no type as a signed one and has
    ///  no '-', so a whole number below zero and most floats are written as an unsigned one
    std::string data_field_for_bits(const std::string_view name, const uint64_t bits) {
      const bool signed_fits = bits <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
      return std::format("  .{} : {}= {}", name, signed_fits ? "" : "uint64 ", bits);
    }

    std::string describe_parameters(const function_descriptor& function) {
      std::string result;
      size_t count = 0;
      for (const value_descriptor& param : function.params) {
        std::string name{ param.name };
        if (!param.enum_name.empty()) {
          name = std::format("{} (a value of {})", name, param.enum_name);
        } else if (param.kind != device_value_kind::INTEGER) {
          name = std::format("{} ({})", name, device_value_kind_name(param.kind));
        }
        result += std::format("{}{}", count++ == 0 ? "" : ", ", name);
      }
      return std::format("{} argument(s){}{}", count, count == 0 ? "" : ": ", result);
    }

    std::string list_values(const struct_descriptor& shape) {
      std::string result;
      for (const value_descriptor& value : shape.fields) {
        result += std::format("{}{}", result.empty() ? "" : ", ", value.name);
      }
      return result;
    }

    std::string list_functions(const command_device& device) {
      std::string result;
      for (const function_descriptor& function : device.functions()) {
        result += std::format("{}{}", result.empty() ? "" : ", ", function.name);
      }
      return result;
    }

  }  // namespace

  command_lowering::command_lowering(const command_bus& bus, const std::string_view unit_name, std::span<const command_function_signature> imported, command_lowering_options options)
      : bus(bus), unit(unit_name), stem(options.stem.empty() ? unit_stem(unit_name) : options.stem), data_block(std::format("d_{}", stem)), options(options) {
    /// a kind that is no kind is an error in the file that wrote it; here it is a whole number
    for (const command_function_signature& signature : imported) {
      function_info info = { .param_count = signature.param_count, .kind = kind_from_word(signature.kind).value_or(CMD_KIND_WHOLE) };
      for (size_t i = 0; i < signature.param_count; ++i) {
        info.params.push_back(i < signature.param_kinds.size() ? kind_from_word(signature.param_kinds[i]).value_or(CMD_KIND_WHOLE) : CMD_KIND_WHOLE);
      }
      functions[signature.name] = std::move(info);
    }
  }

  std::string command_lowering::unit_stem(const std::string_view unit_name) {
    return sanitize(filepath{ unit_name }.stem().string());
  }

  std::string command_lowering::unit_path_stem(std::string_view unit_name) {
    return sanitize(filepath{ unit_name }.replace_extension().generic_string());
  }

  std::string command_lowering::text_field(std::string_view name, const std::string& text) {
    return data_field_for_text(name, text);
  }

  opt<command_kind> command_lowering::kind_from_word(const std::string_view word) {
    constexpr std::array<std::pair<std::string_view, command_kind>, 10> kWords = { {
      { "int", CMD_KIND_WHOLE },
      { "float", CMD_KIND_FLOAT },
      { "bool", CMD_KIND_BOOL },
      { "text", CMD_KIND_TEXT },
      { "asset", CMD_KIND_ASSET },
      { "object", CMD_KIND_OBJECT },
      { "vec2", CMD_KIND_VEC2 },
      { "vec3", CMD_KIND_VEC3 },
      { "vec4", CMD_KIND_VEC4 },
      { "quat", CMD_KIND_QUAT },
    } };
    for (const auto& [name, kind] : kWords) {
      if (name == word) {
        return kind;
      }
    }
    return std::nullopt;
  }

  std::string_view command_lowering::kind_name(const command_kind kind) {
    switch (kind) {
      case CMD_KIND_WHOLE: return "a whole number";
      case CMD_KIND_FLOAT: return "a float";
      case CMD_KIND_BOOL: return "a bool";
      case CMD_KIND_TEXT: return "a text";
      case CMD_KIND_OBJECT: return "an object";
      case CMD_KIND_ASSET: return "an asset";
      case CMD_KIND_VEC2: return "a vec2";
      case CMD_KIND_VEC3: return "a vec3";
      case CMD_KIND_VEC4: return "a vec4";
      case CMD_KIND_QUAT: return "a quat";
      case CMD_KIND_STRUCT: return "a struct";
      default: return "nothing";
    }
  }

  command_lowering_result command_lowering::lower(const command_file& file, diagnostic_engine* diag) {
    OTHER_ASSERT(diag != nullptr, "Diagnostic engine must not be null");
    OTHER_ASSERT(file.valid, "Only a file that parsed can be lowered: {}", unit);
    PROFILE_SECTION("command_lowering::lower");
    diagnostics = diag;

    /// this file's enums beside the build's. the engine's own names are the engine's
    for (const command_enum& declared : file.enums) {
      if (bus.find_enum(declared.name) != nullptr) {
        report(VM_DIAGNOSTIC_ERROR, SEMA_DUPLICATE_NAME, declared.span, std::format("the engine has an enum called '{}'; this one needs another name", declared.name));
        continue;
      }
      options.enums.try_emplace(declared.name, declared.values);
    }

    /// names first, so a function can use a function or a file-level variable written below it
    scopes.emplace_back();
    for (const command_function& function : file.functions) {
      guarded([&] { declare_function(function); });
    }
    for (const command_stmt& stmt : file.statements) {
      if (stmt.kind == CMD_STMT_LET) {
        guarded([&] { declare_file_variable(stmt); });
      }
    }

    command_lowering_result result;
    for (const command_function& function : file.functions) {
      guarded([&] { lower_function(function); });
    }
    for (const command_hook& hook : file.hooks) {
      guarded([&] { lower_hook(hook, result.hooks); });
    }
    lower_file_statements(file);
    check_recursion(file);
    if (options.main_unit) {
      result.hooks.push_back({ .name = "main", .block = std::format("m_{}", stem), .unit = unit, .main = true });
    }

    result.success = !failed;
    if (result.success) {
      result.oasm = assemble(result.origins);
      result.edges = std::move(named_edges);
    }
    return result;
  }

  void command_lowering::fail(vm_error_code code, const source_span& span, const std::string& message) const {
    throw ocmd_toolchain_error(code, span, message);
  }

  void command_lowering::report(diagnostic_severity severity, vm_error_code code, const source_span& span, const std::string& message) {
    failed = failed || severity >= VM_DIAGNOSTIC_ERROR;
    diagnostics->emit({ .severity = severity, .error_code = code, .phase = VM_PHASE_SEMA, .span = span, .final_message = message });
  }

  /// one function, hook or file-level statement: an error ends it and the next one is still checked
  template <typename Fn>
  void command_lowering::guarded(Fn&& item) {
    reset_item();
    try {
      item();
    } catch (const ocmd_toolchain_error& e) {
      report(VM_DIAGNOSTIC_ERROR, e.error, e.loc, e.msg);
    }
  }

  void command_lowering::reset_item() {
    scopes.resize(1);
    loops.clear();
    live_temps = 0;
    current_origin = {};
    in_function = false;
    current_function.clear();
    current_kind = CMD_KIND_WHOLE;
    current_result.clear();
    current_gives = "a handler gives back a whole number";
  }

  std::string command_lowering::new_field(const std::string_view prefix, const std::string_view name) {
    std::string field = name.empty() ? std::format("{}_{}", prefix, next_field++) : std::format("{}_{}_{}", prefix, next_field++, name);
    data.push_back(std::format("  .{} : = 0", field));
    return field;
  }

  /// a row and a function are handed the address of the first, so they are never apart
  std::string command_lowering::new_place(const std::string_view prefix, const size_t parts, const std::string_view name) {
    std::string place = name.empty() ? std::format("{}_{}", prefix, next_field++) : std::format("{}_{}_{}", prefix, next_field++, name);
    for (size_t i = 0; i < parts; ++i) {
      data.push_back(std::format("  .{} : = 0", part(place, i)));
    }
    return place;
  }

  std::string command_lowering::new_struct_place(const std::string_view prefix, const struct_descriptor& shape, const std::string_view name) {
    std::string place = name.empty() ? std::format("{}_{}", prefix, next_field++) : std::format("{}_{}_{}", prefix, next_field++, name);
    for (const value_descriptor& value : shape.fields) {
      for (size_t i = 0; i < places_of(value); ++i) {
        data.push_back(std::format("  .{} : = 0", part(value_place(place, value.name), i)));
      }
    }
    return place;
  }

  void command_lowering::copy_struct(const std::string& from, const std::string& to, const struct_descriptor& shape) {
    for (const value_descriptor& value : shape.fields) {
      copy_place(value_place(from, value.name), value_place(to, value.name), places_of(value));
    }
  }

  uint8_t command_lowering::take_temp(const source_span& span) {
    if (live_temps == kTempCount) {
      fail(SEMA_NOT_SUPPORTED, span, "this expression is nested too deeply; move part of it into a 'let'");
    }
    return static_cast<uint8_t>(kFirstTemp + live_temps++);
  }

  void command_lowering::release(const lowered& value) {
    if (value.kind != CMD_KIND_NOTHING && parts_of(value.kind) == 0) {
      release_temp();
    }
  }

  size_t command_lowering::intern(const std::string& text) {
    const auto found = std::ranges::find(texts, text, &pooled_text::text);
    if (found != texts.end()) {
      return static_cast<size_t>(found - texts.begin());
    }
    texts.push_back({ .text = text });
    return texts.size() - 1;
  }

  opt<size_t> command_lowering::constant_text(const command_expr& expr) {
    if (expr.kind == CMD_EXPR_STRING) {
      return intern(expr.text);
    }
    if (expr.kind == CMD_EXPR_NAME) {
      const variable* found = find_variable(expr.text);
      return found != nullptr ? found->constant_text : std::nullopt;
    }
    return std::nullopt;
  }

  const command_lowering::variable* command_lowering::find_variable(const std::string& name) const {
    for (const auto& scope : scopes | std::views::reverse) {
      if (const auto found = scope.find(name); found != scope.end()) {
        return &found->second;
      }
    }
    return nullptr;
  }

  void command_lowering::load_integer(const std::string_view target, uint64_t value, const source_span& span) {
    if (value > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
      fail(SEMA_NOT_SUPPORTED, span, std::format("{} is too large; numbers above {} are not supported yet", value, std::numeric_limits<int64_t>::max()));
    }
    load_bits(target, value);
  }

  /// 'set' takes 8 bits and drops the rest without a word, and 'add' takes 16. anything more
  ///  is a field
  void command_lowering::load_bits(const std::string_view target, const uint64_t bits) {
    if (bits <= 0xFF) {
      emit("set {}, {}", target, bits);
    } else if (bits <= 0xFFFF) {
      emit("set {}, 0", target);
      emit("add {}, {}", target, bits);
    } else {
      const auto [held, added] = constants.try_emplace(bits);
      if (added) {
        held->second = std::format("k_{}", next_field++);
        data.push_back(data_field_for_bits(held->second, bits));
      }
      emit("set {}, [{}.{}]", target, data_block, held->second);
    }
  }

  void command_lowering::load_text(const std::string_view target, size_t text) {
    texts[text].packed = true;
    emit("set {}, {}.s_{}", target, data_block, text);
    emit("set re, [{}.s_{}_hi]", data_block, text);
    emit("or {0}, re, {0}", target);
  }

  bool command_lowering::load_literal(const std::string_view target, const command_expr& source, const command_kind want, const std::string& takes) {
    if (const opt<size_t> text = constant_text(source); text.has_value()) {
      need_fit(CMD_KIND_TEXT, want, source.span, takes);
      load_text(target, *text);
      adapt(target, CMD_KIND_TEXT, want);
      return true;
    }
    if (const opt<enum_constant> named = enum_value(source); named.has_value()) {
      need_fit(CMD_KIND_WHOLE, want, source.span, takes);
      load_integer(target, named->value, source.span);
      adapt(target, CMD_KIND_WHOLE, want);
      return true;
    }
    /// a number written out is written as what is taken, with nothing run to make it so
    if (const opt<number_literal> number = literal_number(source); number.has_value()) {
      need_fit(number->decimal ? CMD_KIND_FLOAT : CMD_KIND_WHOLE, want, source.span, takes);
      load_bits(target, want == CMD_KIND_BOOL ? uint64_t{ number->whole != 0 } : bits_of(*number, want == CMD_KIND_FLOAT));
      return true;
    }
    /// null is 0, which is the same bits as a float as it is whole
    if (source.kind == CMD_EXPR_BOOL || source.kind == CMD_EXPR_NULL || source.kind == CMD_EXPR_INTEGER) {
      need_fit(source.kind == CMD_EXPR_BOOL ? CMD_KIND_BOOL : CMD_KIND_WHOLE, want, source.span, takes);
      load_integer(target, source.kind == CMD_EXPR_NULL ? 0 : source.integer, source.span);
      return true;
    }
    return false;
  }

  command_kind command_lowering::kind_from(const std::string& word, const source_span& span, const std::string_view of) const {
    if (word.empty()) {
      return CMD_KIND_WHOLE;
    }
    const opt<command_kind> kind = kind_from_word(word);
    if (!kind.has_value()) {
      fail(SEMA_UNKNOWN_NAME, span, std::format("'{}' is not a kind, so it cannot be the kind of {}. the kinds are: {}", word, of, kKindWords));
    }
    return *kind;
  }

  void command_lowering::declare_function(const command_function& function) {
    if (functions.contains(function.name)) {
      fail(SEMA_DUPLICATE_NAME, function.span, std::format("there is already a function named '{}' in this build", function.name));
    }
    if (function.params.size() > kMaxArguments) {
      fail(SEMA_NOT_SUPPORTED, function.span, std::format("'{}' has {} parameters; a function can have {}", function.name, function.params.size(), kMaxArguments));
    }

    function_info info = { .param_count = function.params.size(), .kind = kind_from(function.kind, function.span, std::format("what '{}' gives back", function.name)) };
    for (size_t i = 0; i < function.params.size(); ++i) {
      const std::string word = i < function.param_kinds.size() ? function.param_kinds[i] : std::string{};
      info.params.push_back(kind_from(word, function.span, std::format("'{}', a parameter of '{}'", function.params[i], function.name)));
    }
    functions[function.name] = std::move(info);
  }

  /// a file-level 'let' with a literal on the right needs no code, so it holds its value in every
  ///  build, including one where this file's statements are not run
  void command_lowering::declare_file_variable(const command_stmt& stmt) {
    if (scopes.front().contains(stmt.name)) {
      fail(SEMA_DUPLICATE_NAME, stmt.span, std::format("'{}' is already declared in this file", stmt.name));
    }

    /// a variable given an asset stands for the asset's name, which is what the build knows it by
    if (!stmt.declared.empty()) {
      scopes.front()[stmt.name] = { .constant_text = intern(command_asset_lowering::bound_name(stmt)) };
      return;
    }
    if (const auto asset = options.included.find(stmt.included); !stmt.included.empty() && asset != options.included.end()) {
      scopes.front()[stmt.name] = { .constant_text = intern(asset->second) };
      return;
    }

    const command_expr& value = stmt.exprs.front();
    if (value.kind == CMD_EXPR_STRING) {
      scopes.front()[stmt.name] = { .constant_text = intern(value.text) };
      return;
    }
    if (value.kind == CMD_EXPR_EDGE) {
      scopes.front()[stmt.name] = { .edge = std::pair{ intern(value.text), intern(value.member) } };
      named_edges.push_back({ .from = value.text, .to = value.member, .unit = unit, .at = value.span.start });
      return;
    }

    /// a struct's fields are named apart from every other variable's: 'a.b' of one must
    ///  not be the field of a variable 'a_b'
    if (const struct_descriptor* shape = struct_of(value); shape != nullptr) {
      const std::string place = std::format("sv_{}", stmt.name);
      for (const value_descriptor& held : shape->fields) {
        for (size_t i = 0; i < places_of(held); ++i) {
          data.push_back(data_field_for_bits(part(value_place(place, held.name), i), 0));
        }
      }
      scopes.front()[stmt.name] = { .field = place, .kind = CMD_KIND_STRUCT, .shape = shape };
      return;
    }

    /// a command that gives nothing back is refused where its line is lowered
    const command_kind found = kind_of(value);
    const command_kind kind = found == CMD_KIND_NOTHING ? CMD_KIND_WHOLE : found;
    const std::string field = std::format("v_{}", stmt.name);
    if (const size_t parts = parts_of(kind); parts != 0) {
      const bool written = is_vector_literal(value);
      for (size_t i = 0; i < parts; ++i) {
        const uint64_t start = written ? bits_of(*literal_number(value.operands[i]), true) : 0;
        data.push_back(data_field_for_bits(part(field, i), start));
      }
      scopes.front()[stmt.name] = { .field = field, .kind = kind };
      return;
    }

    uint64_t start = 0;
    if (const opt<enum_constant> named = enum_value(value); named.has_value()) {
      /// written out like a number, so it holds in a file whose statements are not run
      start = named->value;
    } else if (const opt<number_literal> number = literal_number(value); number.has_value()) {
      start = bits_of(*number, number->decimal);
    } else if (value.kind == CMD_EXPR_INTEGER) {
      fail(SEMA_NOT_SUPPORTED, value.span, std::format("{} is too large; numbers above {} are not supported yet", value.integer, std::numeric_limits<int64_t>::max()));
    } else if (value.kind == CMD_EXPR_BOOL) {
      start = value.integer;
    }
    data.push_back(data_field_for_bits(field, start));
    scopes.front()[stmt.name] = { .field = field, .kind = kind };
  }

  void command_lowering::lower_function(const command_function& function) {
    in_function = true;
    current_function = function.name;
    calls[function.name];
    /// declare_function said so already if a kind here is no kind
    current_kind = kind_from_word(function.kind).value_or(CMD_KIND_WHOLE);
    current_gives = function.kind.empty() ? std::format("'{0}' gives back a whole number, as no kind is written before its name ('fn float {0}(...)')", function.name) :
                                            std::format("'{}' gives back {}", function.name, kind_name(current_kind));

    add_line(std::format("$f_{}:", function.name));
    /// the lines that take the arguments and the closing return belong to the line with 'fn' on it
    const origin_scope origin(*this, function.span.start);
    scopes.emplace_back();
    const size_t result_parts = parts_of(current_kind);
    if (result_parts != 0) {
      current_result = new_place("r", result_parts, function.name);
    }
    for (size_t i = 0; i < function.params.size(); ++i) {
      const command_kind kind = i < function.param_kinds.size() ? kind_from_word(function.param_kinds[i]).value_or(CMD_KIND_WHOLE) : CMD_KIND_WHOLE;
      take_parameter(i, function.params[i], kind, function.span, std::format("'{}'", function.name));
    }
    for (const command_stmt& stmt : function.body) {
      lower_statement(stmt);
    }

    /// reached when the body ends without a 'return': the result is null, or a vector of
    ///  zeros, and the status is success
    if (result_parts != 0) {
      emit("set re, 0");
      for (size_t p = 0; p < result_parts; ++p) {
        emit("write re, {}.{}", data_block, part(current_result, p));
      }
      emit("set rf, {}.{}", data_block, part(current_result, 0));
    } else {
      emit("set rf, 0");
    }
    emit("set rflag, 0");
    emit("ret");
    add_line("end");
    add_line("");
  }

  void command_lowering::take_parameter(const size_t index, const std::string& name, const command_kind kind, const source_span& span, const std::string_view of) {
    if (scopes.back().contains(name)) {
      fail(SEMA_DUPLICATE_NAME, span, std::format("{} has two parameters named '{}'", of, name));
    }
    const size_t parts = parts_of(kind);
    if (parts == 0) {
      const std::string field = new_field("l", name);
      emit("write {}, {}.{}", reg(index), data_block, field);
      scopes.back()[name] = { .field = field, .kind = kind };
      return;
    }

    /// a vector comes as the address of the caller's own, and is the block's to change
    const std::string place = new_place("l", parts, name);
    for (size_t p = 0; p < parts; ++p) {
      emit("peek {}, re", reg(index));
      emit("write re, {}.{}", data_block, part(place, p));
      if (p + 1 < parts) {
        emit("add {}, 8", reg(index));
      }
    }
    scopes.back()[name] = { .field = place, .kind = kind };
  }

  void command_lowering::lower_hook(const command_hook& hook, ostd::vector<command_hook_record>& records) {
    command_hook_record record = { .name = hook.name, .engine_event = hook.engine_event, .unit = unit, .moment = hook.moment, .at = hook.span.start };
    if (hook.moment != CMD_SCENE_MOMENT_NONE) {
      /// what was written is a scene, or the scene an edge leaves and the one it leads to
      std::string first = hook.name;
      std::string second = hook.to;
      if (hook.by_variable) {
        const variable* held = find_variable(hook.name);
        if (held == nullptr || (!held->edge.has_value() && !held->constant_text.has_value())) {
          fail(SEMA_UNKNOWN_NAME, hook.span,
               std::format("'{0}' is not a scene or an edge. give it one outside every block: 'let {0} = \"A\"' or 'let {0} = \"A\" |> \"B\"'", hook.name));
        }
        first = held->edge.has_value() ? texts[held->edge->first].text : texts[*held->constant_text].text;
        second = held->edge.has_value() ? texts[held->edge->second].text : std::string{};
      } else if (!second.empty()) {
        named_edges.push_back({ .from = first, .to = second, .unit = unit, .at = hook.span.start });
      }

      /// leaving is told by the scene left, entering by the scene entered
      const bool leaving = hook.moment == CMD_SCENE_MOMENT_EXIT;
      const bool one_edge = !second.empty();
      record.scene = leaving || !one_edge ? first : second;
      record.other = !one_edge ? std::string{} : (leaving ? second : first);
      record.name = one_edge ? std::format("{} \"{}\" |> \"{}\"", leaving ? "exit" : "enter", first, second) : std::format("{} \"{}\"", leaving ? "exit" : "enter", first);
      record.block = one_edge ? std::format("h_{}_{}_{}_to_{}", stem, leaving ? "exit" : "enter", sanitize(first), sanitize(second)) :
                                std::format("h_{}_{}_{}", stem, leaving ? "exit" : "enter", sanitize(first));
    } else if (!hook.engine_event && !get_hook_id(hook.name).has_value()) {
      std::string names;
      for (const auto& h : vm_hooks()) {
        names += std::format("{}{}", names.empty() ? "" : ", ", h.name);
      }
      fail(SEMA_UNKNOWN_NAME, hook.span, std::format("'{}' is not a VM hook. the hooks are: {}; an engine event is written in quotes", hook.name, names));
    }

    if (record.block.empty()) {
      record.block = std::format("h_{}_{}", stem, sanitize(hook.name));
    }
    const std::string& block = record.block;
    if (std::ranges::find(records, block, &command_hook_record::block) != records.end()) {
      fail(SEMA_DUPLICATE_NAME, hook.span, std::format("this file already has a handler for '{}'", record.name));
    }

    /// what it is handed: an event's values, each as the kind the handler says and by the
    ///  name it gives it, and the two scenes of a change, which are whole numbers
    const bool of_scenes = hook.moment != CMD_SCENE_MOMENT_NONE;
    const size_t most = of_scenes ? 2 : (hook.engine_event ? command_device::kMaxArguments : 0);
    if (hook.params.size() > most) {
      if (of_scenes) {
        fail(SEMA_BAD_CALL, hook.span, "a handler of a change of scene is handed two values, the scene left and the scene entered: 'on enter \"Level\" (from, to)'");
      }
      if (hook.engine_event) {
        fail(SEMA_BAD_CALL, hook.span,
             std::format("a handler of an event is handed {} values at most, each by its name in the event: 'on \"hit\" (object who, vec3 where)'", command_device::kMaxArguments));
      }
      fail(SEMA_BAD_CALL, hook.span,
           std::format("'{}' is a hook of the load, and is handed nothing; a handler of an event or of a change of scene names what it is handed", hook.name));
    }
    ostd::vector<command_kind> handed;
    for (size_t i = 0; i < hook.params.size(); ++i) {
      handed.push_back(kind_from(hook.param_kinds[i], hook.span, std::format("'{}', which this handler is handed", hook.params[i])));
      if (of_scenes && handed.back() != CMD_KIND_WHOLE) {
        fail(SEMA_BAD_VALUE, hook.span, std::format("a handler of a change of scene is handed the two scenes as whole numbers, so '{}' cannot be {}", hook.params[i], kind_name(handed.back())));
      }
    }
    if (hook.engine_event) {
      for (size_t i = 0; i < handed.size(); ++i) {
        record.takes.push_back(device_kind_of(handed[i]));
        record.take_names.push_back(hook.params[i]);
      }
    }
    in_function = true;

    add_line(std::format("${}:", block));
    const origin_scope origin(*this, hook.span.start);
    scopes.emplace_back();
    for (size_t i = 0; i < hook.params.size(); ++i) {
      take_parameter(i, hook.params[i], handed[i], hook.span, "this handler");
    }
    lower_block(hook.body);
    scopes.pop_back();
    emit("set rf, 0");
    emit("set rflag, 0");
    emit("ret");
    add_line("end");
    add_line("");
    records.push_back(std::move(record));
  }

  void command_lowering::lower_file_statements(const command_file& file) {
    const auto runs_code = [this](const command_stmt& stmt) {
      return stmt.kind != CMD_STMT_LET || (stmt.declared.empty() && !needs_no_code(stmt.exprs.front()) && !enum_value(stmt.exprs.front(), true).has_value());
    };
    if (!options.entry_unit && !options.main_unit) {
      const auto first = std::ranges::find_if(file.statements, runs_code);
      if (first != file.statements.end()) {
        report(options.strict ? VM_DIAGNOSTIC_ERROR : VM_DIAGNOSTIC_WARNING, SEMA_DROPPED_STATEMENTS, first->span,
               std::format("'{}' is not the entry file, nor a project's main file, so the statements outside its functions are not run", unit));
      }
      return;
    }

    add_line(std::format("$m_{}:", stem));
    for (const command_stmt& stmt : file.statements) {
      guarded([&] { lower_statement(stmt); });
    }
    if (options.entry_unit) {
      emit("stopdev");
    } else {
      /// a main file is called, and comes back to who called it
      emit("set rf, 0");
      emit("set rflag, 0");
      emit("ret");
    }
    add_line("end");
  }

  /// a function's variables are fields, one copy each, so a second live call would overwrite the first
  void command_lowering::check_recursion(const command_file& file) {
    for (const command_function& function : file.functions) {
      ostd::vector<std::string> pending = calls[function.name];
      ostd::vector<std::string> seen;
      while (!pending.empty()) {
        const std::string callee = pending.back();
        pending.pop_back();
        if (callee == function.name) {
          report(VM_DIAGNOSTIC_ERROR, SEMA_NOT_SUPPORTED, function.span,
                 std::format("'{}' calls itself, directly or through another function; that is not supported yet", function.name));
          break;
        }
        if (std::ranges::find(seen, callee) == seen.end()) {
          seen.push_back(callee);
          if (const auto next = calls.find(callee); next != calls.end()) {
            pending.append_range(next->second);
          }
        }
      }
    }
  }

  std::string command_lowering::assemble(ostd::vector<source_location>& origins) const {
    std::string text = std::format("; generated from {}\n", unit);
    if (options.entry_unit) {
      text += std::format("/entry: m_{}\n", stem);
    }
    text += "\n";

    if (!data.empty() || !texts.empty()) {
      text += std::format("#{} {{\n", data_block);
      for (const std::string& line : data) {
        text += std::format("{}\n", line);
      }
      for (size_t i = 0; i < texts.size(); ++i) {
        text += std::format("{}\n", text_field(std::format("s_{}", i), texts[i].text));
        if (texts[i].packed) {
          text += std::format("  .s_{}_hi : = {}\n", i, uint64_t{ texts[i].text.size() } << kTextLengthShift);
        }
      }
      text += "}\n\n";
    }

    /// everything written so far is the heading and the data, which stand for no statement
    origins.assign(static_cast<size_t>(std::ranges::count(text, '\n')), source_location{});
    for (size_t i = 0; i < code.size(); ++i) {
      text += std::format("{}\n", code[i]);
      origins.push_back(code_origins[i]);
    }
    return text;
  }

  void command_lowering::lower_block(std::span<const command_stmt> statements) {
    scopes.emplace_back();
    for (const command_stmt& stmt : statements) {
      lower_statement(stmt);
    }
    scopes.pop_back();
  }

  void command_lowering::lower_statement(const command_stmt& stmt) {
    const origin_scope origin(*this, stmt.span.start);
    switch (stmt.kind) {
      case CMD_STMT_LET: lower_let(stmt); break;

      case CMD_STMT_ASSIGN: {
        if (!stmt.path.empty()) {
          assign_part(stmt);
          break;
        }
        const variable* target = find_variable(stmt.name);
        if (target == nullptr) {
          fail(SEMA_UNKNOWN_NAME, stmt.span, std::format("'{}' is not a variable; declare it with 'let {} = ...'", stmt.name, stmt.name));
        }
        if (target->constant_text.has_value()) {
          fail(SEMA_NOT_SUPPORTED, stmt.span, std::format("'{}' is a file-level text and cannot be given a new value yet", stmt.name));
        }
        if (target->edge.has_value()) {
          fail(SEMA_NOT_SUPPORTED, stmt.span, std::format("'{}' is an edge between two scenes and cannot be given a new value", stmt.name));
        }
        if (target->kind == CMD_KIND_STRUCT) {
          const struct_descriptor* shape = target->shape;
          if (struct_of(stmt.exprs.front()) != shape) {
            fail(SEMA_BAD_VALUE, stmt.exprs.front().span, std::format("'{}' holds a {}, and is given one by what gives one", stmt.name, shape->name));
          }
          const std::string place = target->field;
          const lowered given = lower_struct(stmt.exprs.front());
          if (given.place != place) {
            copy_struct(given.place, place, *shape);
          }
          break;
        }
        /// a variable keeps the kind it was made with
        const std::string field = target->field;
        const command_kind kind = target->kind;
        const lowered value = lower_expression(stmt.exprs.front());
        refuse_made_text(*target, stmt.name, value.kind, stmt.exprs.front());
        store(value, field, kind, stmt.exprs.front().span, std::format("'{}' is {}", stmt.name, kind_name(kind)));
      } break;

      case CMD_STMT_COMMANDS:
        for (size_t i = 0; i < stmt.exprs.size(); ++i) {
          /// a command leaves its status in rflag, 0 for success. a skipped command leaves it alone
          std::string skip;
          if (i > 0) {
            skip = new_label();
            emit("{} {}", stmt.joins[i - 1] == CMD_TOKEN_AND_AND ? "jne" : "je", skip);
          }
          lower_call(stmt.exprs[i], false);
          if (!skip.empty()) {
            place_label(skip);
          }
        }
        break;

      case CMD_STMT_IF: {
        const std::string otherwise = new_label();
        lower_condition(stmt.exprs.front(), otherwise);
        lower_block(stmt.body);
        if (stmt.else_body.empty()) {
          place_label(otherwise);
          break;
        }
        const std::string end = new_label();
        emit("goto {}", end);
        place_label(otherwise);
        lower_block(stmt.else_body);
        place_label(end);
      } break;

      case CMD_STMT_WHILE: {
        const loop_labels labels = { .top = new_label(), .end = new_label() };
        place_label(labels.top);
        lower_condition(stmt.exprs.front(), labels.end);
        loops.push_back(labels);
        lower_block(stmt.body);
        loops.pop_back();
        emit("goto {}", labels.top);
        place_label(labels.end);
      } break;

      case CMD_STMT_RETURN: {
        if (!in_function) {
          fail(SEMA_MISPLACED_STATEMENT, stmt.span, "'return' is only allowed inside a function or a handler");
        }
        const size_t parts = parts_of(current_kind);
        if (stmt.exprs.empty()) {
          if (parts != 0) {
            fail(SEMA_BAD_VALUE, stmt.span, std::format("{}, so 'return' needs a value", current_gives));
          }
          emit("set rf, 0");
        } else {
          lowered value = lower_expression(stmt.exprs.front());
          convert(value, current_kind, stmt.exprs.front().span, current_gives);
          if (parts != 0) {
            /// left in the function's own fields, and their address given: nothing of a call
            ///  outlives it but its fields
            if (value.place != current_result) {
              copy_place(value.place, current_result, parts);
            }
            emit("set rf, {}.{}", data_block, part(current_result, 0));
          } else {
            emit("mov {}, rf", reg(value.reg));
            release_temp();
          }
        }
        emit("set rflag, 0");
        emit("ret");
      } break;

      case CMD_STMT_BREAK:
      case CMD_STMT_CONTINUE:
        if (loops.empty()) {
          fail(SEMA_MISPLACED_STATEMENT, stmt.span, std::format("'{}' is only allowed inside a 'while'", stmt.kind == CMD_STMT_BREAK ? "break" : "continue"));
        }
        emit("goto {}", stmt.kind == CMD_STMT_BREAK ? loops.back().end : loops.back().top);
        break;

      default: OTHER_ASSERT(false, "Unhandled statement kind {}", static_cast<uint32_t>(stmt.kind));
    }
  }

  void command_lowering::lower_let(const command_stmt& stmt) {
    /// an asset is not made by running anything; declare_file_variable gave the variable its name
    if (!stmt.declared.empty()) {
      return;
    }
    const command_expr& value = stmt.exprs.front();
    const bool file_level = !in_function && scopes.size() == 1;
    if (file_level) {
      /// declare_file_variable made the fields, and gave them the value when that is a literal
      const variable* target = find_variable(stmt.name);
      if (target == nullptr || needs_no_code(value) || enum_value(value, true).has_value()) {
        return;
      }
      if (target->kind == CMD_KIND_STRUCT) {
        const struct_descriptor* shape = target->shape;
        const std::string place = target->field;
        if (struct_of(value) != shape) {
          fail(SEMA_BAD_VALUE, value.span, std::format("'{}' was taken for a {} by what is written above it", stmt.name, shape->name));
        }
        const lowered given = lower_struct(value);
        copy_struct(given.place, place, *shape);
        return;
      }
      /// its kind was read before any code was: a name written below it was not known then
      const std::string field = target->field;
      const command_kind kind = target->kind;
      const lowered made = lower_expression(value);
      refuse_made_text(*target, stmt.name, made.kind, value);
      store(made, field, kind, value.span, std::format("'{}' was taken for {} by what is written above it", stmt.name, kind_name(kind)));
      return;
    }

    if (scopes.back().contains(stmt.name)) {
      fail(SEMA_DUPLICATE_NAME, stmt.span, std::format("'{}' is already declared in this block", stmt.name));
    }
    if (const struct_descriptor* shape = struct_of(value); shape != nullptr) {
      const lowered given = lower_struct(value);
      variable held = { .kind = CMD_KIND_STRUCT, .shape = shape };
      held.field = given.owned ? given.place : new_struct_place("l", *shape, stmt.name);
      if (!given.owned) {
        copy_struct(given.place, held.field, *shape);
      }
      scopes.back()[stmt.name] = std::move(held);
      return;
    }
    /// the value is worked out first, so 'let x = x + 1' reads the outer x. the variable is
    ///  the kind its value is
    const lowered result = lower_expression(value);
    variable made = { .kind = result.kind };
    if (const size_t parts = parts_of(result.kind); parts != 0) {
      made.field = result.owned ? result.place : new_place("l", parts, stmt.name);
      if (!result.owned) {
        copy_place(result.place, made.field, parts);
      }
    } else {
      made.field = new_field("l", stmt.name);
      emit("write {}, {}.{}", reg(result.reg), data_block, made.field);
      release_temp();
    }
    scopes.back()[stmt.name] = std::move(made);
  }

  /// je and jne read rflag and nothing else, so the value is moved there to branch on it
  void command_lowering::lower_condition(const command_expr& condition, const std::string& false_label) {
    const lowered value = lower_expression(condition);
    need_truth(value, condition.span, "a condition");
    emit("mov {}, rflag", reg(value.reg));
    release_temp();
    emit("je {}", false_label);
  }

  command_lowering::lowered command_lowering::lower_expression(const command_expr& expr) {
    if (const opt<enum_constant> named = enum_value(expr); named.has_value()) {
      const uint8_t target = take_temp(expr.span);
      load_integer(reg(target), named->value, expr.span);
      return { .reg = target };
    }
    if (const struct_descriptor* shape = struct_of(expr); shape != nullptr) {
      fail(SEMA_BAD_VALUE, expr.span,
           std::format("this is a {0}, which is several values under names. it is kept in a variable and read by them: 'let found = ...', then 'found.{1}'. it has: {2}", shape->name,
                       shape->fields.front().name, list_values(*shape)));
    }

    switch (expr.kind) {
      case CMD_EXPR_INTEGER:
      case CMD_EXPR_BOOL:
      case CMD_EXPR_NULL: {
        const uint8_t target = take_temp(expr.span);
        load_integer(reg(target), expr.kind == CMD_EXPR_NULL ? 0 : expr.integer, expr.span);
        return { .reg = target, .kind = expr.kind == CMD_EXPR_BOOL ? CMD_KIND_BOOL : CMD_KIND_WHOLE };
      }

      case CMD_EXPR_DECIMAL: {
        const uint8_t target = take_temp(expr.span);
        load_bits(reg(target), std::bit_cast<uint64_t>(expr.decimal));
        return { .reg = target, .kind = CMD_KIND_FLOAT };
      }

      case CMD_EXPR_VECTOR: return lower_vector_literal(expr);

      case CMD_EXPR_STRING: {
        const uint8_t target = take_temp(expr.span);
        load_text(reg(target), intern(expr.text));
        return { .reg = target, .kind = CMD_KIND_TEXT };
      }

      case CMD_EXPR_NAME: {
        const variable* source = find_variable(expr.text);
        if (source == nullptr) {
          fail(SEMA_UNKNOWN_NAME, expr.span, std::format("'{}' is not a variable. a command used as a value is written '{}()'", expr.text, expr.text));
        }
        if (source->edge.has_value()) {
          fail(SEMA_BAD_CALL, expr.span, std::format("'{}' is a way between two scenes, not a value; it can be given to 'scene change', 'on exit' and 'on enter'", expr.text));
        }
        /// a vector is read where it is
        if (parts_of(source->kind) != 0) {
          return { .kind = source->kind, .place = source->field };
        }
        const uint8_t target = take_temp(expr.span);
        if (source->constant_text.has_value()) {
          load_text(reg(target), *source->constant_text);
          return { .reg = target, .kind = CMD_KIND_TEXT };
        }
        emit("set {}, [{}.{}]", reg(target), data_block, source->field);
        return { .reg = target, .kind = source->kind };
      }

      case CMD_EXPR_UNARY: return lower_unary(expr);

      case CMD_EXPR_BINARY: return lower_binary(expr);

      case CMD_EXPR_CALL:
      case CMD_EXPR_MEMBER: {
        if (const opt<struct_part> held = struct_part_of(expr); held.has_value()) {
          /// a vector is read where it is
          if (!held->part.has_value() && parts_of(held->kind) != 0) {
            return { .kind = held->kind, .place = held->place };
          }
          const uint8_t target = take_temp(expr.span);
          emit("set {}, [{}.{}]", reg(target), data_block, part(held->place, held->part.value_or(0)));
          return { .reg = target, .kind = held->part.has_value() ? CMD_KIND_FLOAT : held->kind };
        }
        if (const opt<field_place> at = field_of(expr); at.has_value()) {
          return read_field(*at, expr.span);
        }
        /// 'v.x' alone on the right of a 'let' is read as a command with no arguments
        if (const opt<std::string> field = vector_part(expr); field.has_value()) {
          const uint8_t target = take_temp(expr.span);
          emit("set {}, [{}.{}]", reg(target), data_block, *field);
          return { .reg = target, .kind = CMD_KIND_FLOAT };
        }
        if (expr.kind == CMD_EXPR_CALL) {
          return lower_call(expr, true);
        }
        fail(SEMA_UNKNOWN_NAME, expr.span,
             std::format("'{0}' is not an enum, so '{0}.{1}' is not a value; a part is read of a variable that holds a vector, and a component's field of one that holds an object", expr.text,
                         expr.member));
      }

      case CMD_EXPR_EDGE: fail(SEMA_NOT_SUPPORTED, expr.span, "an edge can be given to a variable only by a 'let' outside every block");

      default: OTHER_ASSERT(false, "Unhandled expression kind {}", static_cast<uint32_t>(expr.kind));
    }
    return {};
  }

  command_lowering::lowered command_lowering::lower_operand(const command_expr& expr, const bool decimal) {
    if (const opt<number_literal> number = literal_number(expr); decimal && number.has_value()) {
      const uint8_t target = take_temp(expr.span);
      load_bits(reg(target), bits_of(*number, true));
      return { .reg = target, .kind = CMD_KIND_FLOAT };
    }
    return lower_expression(expr);
  }

  command_lowering::lowered command_lowering::lower_unary(const command_expr& expr) {
    const command_expr& operand = expr.operands.front();
    if (expr.op == CMD_TOKEN_BANG) {
      lowered value = lower_expression(operand);
      need_truth(value, operand.span, "'!'");
      invert(value.reg);
      value.kind = CMD_KIND_BOOL;
      return value;
    }

    /// '-1' is the number, with nothing taken away from anything
    if (const opt<number_literal> number = literal_number(expr); number.has_value()) {
      const uint8_t target = take_temp(expr.span);
      load_bits(reg(target), bits_of(*number, number->decimal));
      return { .reg = target, .kind = number->decimal ? CMD_KIND_FLOAT : CMD_KIND_WHOLE };
    }

    lowered value = lower_expression(operand);
    if (const size_t parts = parts_of(value.kind); parts != 0 && value.kind != CMD_KIND_QUAT) {
      const std::string place = new_place("t", parts);
      const uint8_t zero = take_temp(expr.span);
      for (size_t i = 0; i < parts; ++i) {
        emit("set {}, 0", reg(zero));
        emit("set re, [{}.{}]", data_block, part(value.place, i));
        emit("fsub {}, re", reg(zero));
        emit("write {}, {}.{}", reg(zero), data_block, part(place, i));
      }
      release_temp();
      return { .kind = value.kind, .place = place, .owned = true };
    }
    if (!is_number(value.kind)) {
      fail(SEMA_BAD_VALUE, operand.span, std::format("'-' works on numbers and vectors, and was given {}", kind_name(value.kind)));
    }

    const bool decimal = value.kind == CMD_KIND_FLOAT;
    emit("set re, 0");
    emit("{} re, {}", decimal ? "fsub" : "sub", reg(value.reg));
    emit("mov re, {}", reg(value.reg));
    value.kind = decimal ? CMD_KIND_FLOAT : CMD_KIND_WHOLE;
    return value;
  }

  command_lowering::lowered command_lowering::lower_binary(const command_expr& expr) {
    const command_expr& first = expr.operands[0];
    const command_expr& second = expr.operands[1];
    const std::string_view op = op_text(expr.op);

    if (expr.op == CMD_TOKEN_AND_AND || expr.op == CMD_TOKEN_OR_OR) {
      /// the right side is skipped when the left side already decides the answer
      lowered left = lower_expression(first);
      need_truth(left, first.span, std::format("'{}'", op));
      const std::string a = reg(left.reg);
      to_boolean(left);
      const std::string decided = new_label();
      emit("mov {}, rflag", a);
      emit("{} {}", expr.op == CMD_TOKEN_AND_AND ? "je" : "jne", decided);
      lowered right = lower_expression(second);
      need_truth(right, second.span, std::format("'{}'", op));
      to_boolean(right);
      emit("mov {}, {}", reg(right.reg), a);
      release_temp();
      place_label(decided);
      return left;
    }

    /// a whole number written beside a float or a vector is written as a float. not for
    ///  '%', which is refused there and says what it was given
    const command_kind first_kind = kind_of(first);
    const command_kind second_kind = kind_of(second);
    if (expr.op == CMD_TOKEN_PLUS && (first_kind == CMD_KIND_TEXT || second_kind == CMD_KIND_TEXT)) {
      return lower_join(expr);
    }
    const bool beside_float = expr.op != CMD_TOKEN_PERCENT && (first_kind == CMD_KIND_FLOAT || second_kind == CMD_KIND_FLOAT || parts_of(first_kind) != 0 || parts_of(second_kind) != 0);
    lowered left = lower_operand(first, beside_float);
    lowered right = lower_operand(second, beside_float);
    if (parts_of(left.kind) != 0 || parts_of(right.kind) != 0) {
      return lower_vector_binary(expr, left, right);
    }

    const bool arithmetic = expr.op == CMD_TOKEN_PLUS || expr.op == CMD_TOKEN_MINUS || expr.op == CMD_TOKEN_STAR || expr.op == CMD_TOKEN_SLASH || expr.op == CMD_TOKEN_PERCENT;
    const bool sameness = expr.op == CMD_TOKEN_EQUAL_EQUAL || expr.op == CMD_TOKEN_BANG_EQUAL;
    const bool numbers = is_number(left.kind) && is_number(right.kind);
    const bool decimal = numbers && (left.kind == CMD_KIND_FLOAT || right.kind == CMD_KIND_FLOAT);
    const std::string given = std::format("was given {} and {}", kind_name(left.kind), kind_name(right.kind));
    if (sameness) {
      /// an object, an asset and a text are no numbers: they are the same as another or not
      if (!numbers && left.kind != right.kind && left.kind != CMD_KIND_WHOLE && right.kind != CMD_KIND_WHOLE) {
        fail(SEMA_BAD_VALUE, expr.span, std::format("'{}' compares two values of one kind, and {}", op, given));
      }
    } else if (!numbers) {
      fail(SEMA_BAD_VALUE, expr.span,
           std::format("'{}' works on numbers{}, and {}. an object, an asset and a text can be compared with '==' and '!=', handed on, and nothing else", op,
                       arithmetic && expr.op != CMD_TOKEN_PERCENT ? " and vectors" : "", given));
    } else if (expr.op == CMD_TOKEN_PERCENT && decimal) {
      fail(SEMA_BAD_VALUE, expr.span, std::format("'%' works on whole numbers, and {}", given));
    }
    /// two texts are the same by their letters: one that was made is never where another is
    if (sameness && left.kind == CMD_KIND_TEXT && right.kind == CMD_KIND_TEXT) {
      const std::array<lowered, 2> both = { left, right };
      const lowered same = call_row("core", "same_text", both, CMD_KIND_BOOL, expr.span);
      if (expr.op == CMD_TOKEN_BANG_EQUAL) {
        invert(same.reg);
      }
      return same;
    }
    if (decimal) {
      to_float(left);
      to_float(right);
    }

    const std::string a = reg(left.reg);
    const std::string b = reg(right.reg);
    left.kind = arithmetic ? (decimal ? CMD_KIND_FLOAT : CMD_KIND_WHOLE) : CMD_KIND_BOOL;
    switch (expr.op) {
      case CMD_TOKEN_PLUS: emit("{} {}, {}", decimal ? "fadd" : "add", a, b); break;
      case CMD_TOKEN_MINUS: emit("{} {}, {}", decimal ? "fsub" : "sub", a, b); break;
      case CMD_TOKEN_STAR: emit("{} {}, {}", decimal ? "fmul" : "mul", a, b); break;
      case CMD_TOKEN_SLASH: emit("{} {}, {}", decimal ? "fdiv" : "sdiv", a, b); break;
      case CMD_TOKEN_PERCENT: emit("smod {}, {}", a, b); break;
      case CMD_TOKEN_EQUAL_EQUAL: emit("{0} {1}, {2}, {1}", decimal ? "fcmp" : "cmp", a, b); break;
      case CMD_TOKEN_LESS: emit("{0} {1}, {2}, {1}", decimal ? "fcmplt" : "scmplt", a, b); break;
      case CMD_TOKEN_GREATER: emit("{0} {1}, {2}, {1}", decimal ? "fcmpgt" : "scmpgt", a, b); break;
      case CMD_TOKEN_BANG_EQUAL:
        emit("{0} {1}, {2}, {1}", decimal ? "fcmp" : "cmp", a, b);
        invert(left.reg);
        break;
      case CMD_TOKEN_LESS_EQUAL:
      case CMD_TOKEN_GREATER_EQUAL: {
        const bool less = expr.op == CMD_TOKEN_LESS_EQUAL;
        if (!decimal) {
          emit("{0} {1}, {2}, {1}", less ? "scmpgt" : "scmplt", a, b);
          invert(left.reg);
          break;
        }
        /// not 'not greater': what is no number is not less, not more and not the same
        emit("{} {}, {}, re", less ? "fcmplt" : "fcmpgt", a, b);
        emit("fcmp {0}, {1}, {0}", a, b);
        emit("or {0}, re, {0}", a);
      } break;

      default: OTHER_ASSERT(false, "Unhandled binary operator {}", static_cast<uint32_t>(expr.op));
    }
    release_temp();
    return left;
  }

  /// a vector is added to one of its size and taken away from it, and made longer or shorter
  ///  by a number, one field at a time
  command_lowering::lowered command_lowering::lower_vector_binary(const command_expr& expr, const lowered& left, const lowered& right) {
    const std::string_view op = op_text(expr.op);
    const std::string given = std::format("was given {} and {}", kind_name(left.kind), kind_name(right.kind));
    if (left.kind == CMD_KIND_QUAT || right.kind == CMD_KIND_QUAT) {
      fail(SEMA_NOT_SUPPORTED, expr.span, std::format("a quat is kept and handed on, and is not worked with; '{}' {}", op, given));
    }

    if (expr.op == CMD_TOKEN_PLUS || expr.op == CMD_TOKEN_MINUS) {
      if (left.kind != right.kind) {
        fail(SEMA_BAD_VALUE, expr.span, std::format("'{}' takes two vectors of one size, or two numbers, and {}", op, given));
      }
      const size_t parts = parts_of(left.kind);
      const std::string place = new_place("t", parts);
      const uint8_t work = take_temp(expr.span);
      for (size_t i = 0; i < parts; ++i) {
        emit("set {}, [{}.{}]", reg(work), data_block, part(left.place, i));
        emit("set re, [{}.{}]", data_block, part(right.place, i));
        emit("{} {}, re", expr.op == CMD_TOKEN_PLUS ? "fadd" : "fsub", reg(work));
        emit("write {}, {}.{}", reg(work), data_block, part(place, i));
      }
      release_temp();
      return { .kind = left.kind, .place = place, .owned = true };
    }

    const bool vector_first = parts_of(left.kind) != 0;
    const bool by_a_number = (expr.op == CMD_TOKEN_STAR && vector_first != (parts_of(right.kind) != 0)) || (expr.op == CMD_TOKEN_SLASH && vector_first && parts_of(right.kind) == 0);
    if (expr.op != CMD_TOKEN_STAR && expr.op != CMD_TOKEN_SLASH) {
      fail(SEMA_BAD_VALUE, expr.span,
           std::format("'{}' does not work on vectors, and {}. they are added, taken away, and made longer or shorter by a number; compare their numbers one by one: 'a.x == b.x'", op, given));
    }
    lowered scale = vector_first ? right : left;
    if (!by_a_number || !is_number(scale.kind)) {
      fail(SEMA_BAD_VALUE, expr.span, std::format("'{}' makes a vector longer or shorter by a number: 'v {} 2.0', and {}", op, op, given));
    }

    const lowered& vector = vector_first ? left : right;
    const size_t parts = parts_of(vector.kind);
    const std::string place = new_place("t", parts);
    to_float(scale);
    for (size_t i = 0; i < parts; ++i) {
      emit("set re, [{}.{}]", data_block, part(vector.place, i));
      emit("{} re, {}", expr.op == CMD_TOKEN_STAR ? "fmul" : "fdiv", reg(scale.reg));
      emit("write re, {}.{}", data_block, part(place, i));
    }
    release_temp();
    return { .kind = vector.kind, .place = place, .owned = true };
  }

  /// '[1.0, 2.0, 3.0]': each number is written to its field as it is worked out
  command_lowering::lowered command_lowering::lower_vector_literal(const command_expr& expr) {
    const command_kind kind = vector_kind(expr);
    const std::string place = new_place("t", expr.operands.size());
    for (size_t i = 0; i < expr.operands.size(); ++i) {
      const command_expr& source = expr.operands[i];
      if (const opt<number_literal> number = literal_number(source); number.has_value()) {
        load_bits("re", bits_of(*number, true));
        emit("write re, {}.{}", data_block, part(place, i));
        continue;
      }
      lowered value = lower_expression(source);
      convert(value, CMD_KIND_FLOAT, source.span, "a vector is made of numbers");
      emit("write {}, {}.{}", reg(value.reg), data_block, part(place, i));
      release_temp();
    }
    return { .kind = kind, .place = place, .owned = true };
  }

  command_lowering::lowered command_lowering::lower_join(const command_expr& expr) {
    const lowered left = text_of(expr.operands[0]);
    const lowered right = text_of(expr.operands[1]);
    const std::array<lowered, 2> both = { left, right };
    return call_row("core", "join", both, CMD_KIND_TEXT, expr.span);
  }

  /// a number is written as a person would write it, and a yes or no as 'true' or 'false'
  command_lowering::lowered command_lowering::text_of(const command_expr& source) {
    const lowered value = lower_expression(source);
    std::string_view row;
    switch (value.kind) {
      case CMD_KIND_TEXT: return value;
      case CMD_KIND_WHOLE: row = "text_of_int"; break;
      case CMD_KIND_FLOAT: row = "text_of_float"; break;
      case CMD_KIND_BOOL: row = "text_of_bool"; break;
      default:
        fail(SEMA_BAD_VALUE, source.span,
             std::format("'+' joins a text to a text, a number or a yes or no, and was given {}{}", kind_name(value.kind),
                         parts_of(value.kind) != 0 && value.kind != CMD_KIND_QUAT ? "; write its numbers one by one: 'v.x'" : ""));
    }
    return call_row("core", row, std::span{ &value, 1 }, CMD_KIND_TEXT, source.span);
  }

  command_lowering::lowered command_lowering::call_row(const std::string_view device, const std::string_view row, const std::span<const lowered> arguments, const command_kind gives,
                                                       const source_span& span) {
    const command_device* owner = bus.find_device_by_name(device);
    if (owner == nullptr || owner->find_function(row) == nullptr) {
      fail(SEMA_NOT_SUPPORTED, span, std::format("this build has no '{}.{}', which this line is made of", device, row));
    }
    for (size_t i = 0; i < arguments.size(); ++i) {
      emit("mov {}, {}", reg(arguments[i].reg), reg(i));
    }
    emit("syscall {}.{}", device, row);
    for (size_t i = 0; i < arguments.size(); ++i) {
      release_temp();
    }
    const uint8_t result = take_temp(span);
    emit("mov rf, {}", reg(result));
    return { .reg = result, .kind = gives };
  }

  opt<command_lowering::field_place> command_lowering::resolve_field(const std::string& head, const std::string& member, const std::span<const std::string> path, const source_span& span) const {
    const variable* held = find_variable(head);
    if (held == nullptr || held->kind != CMD_KIND_OBJECT) {
      if (path.empty()) {
        return std::nullopt;
      }
      if (held == nullptr) {
        fail(SEMA_UNKNOWN_NAME, span, std::format("'{0}' is not a variable, so '{0}.{1}.{2}' is not a field of anything", head, member, path.front()));
      }
      if (parts_of(held->kind) != 0) {
        fail(SEMA_BAD_VALUE, span, std::format("'{0}' is {1}: '{0}.{2}' is one of its numbers, and a number has no '{3}'", head, kind_name(held->kind), member, path.front()));
      }
      fail(SEMA_BAD_VALUE, span,
           std::format("a field is reached on an object, and '{0}' is {1}{2}", head, kind_name(held->kind),
                       held->kind == CMD_KIND_WHOLE ?
                         std::format(": nothing says it holds an object. write 'object {0}' where it is a parameter, or give it what a command gives back as an object", head) :
                         std::string{}));
    }

    const component_binding_descriptor* component = component_reach::find_component(member);
    if (component == nullptr) {
      std::string names;
      const binding_registry& registry = abi::oe_get_registry();
      for (const uint64_t id : registry.get_component_order()) {
        if (const component_binding_descriptor* described = registry.find_component(id); described != nullptr) {
          names += std::format("{}{}", names.empty() ? "" : ", ", described->name);
        }
      }
      fail(SEMA_UNKNOWN_NAME, span,
           names.empty() ? std::format("'{}' is not a component: no components are described in this build", member) : std::format("'{}' is not a component. the components are: {}", member, names));
    }
    if (path.empty()) {
      fail(SEMA_BAD_VALUE, span, std::format("'{}.{}' is a component, not a value; name one of its fields: {}", head, member, component_reach::list_fields(*component)));
    }
    const field_binding_descriptor* field = component_reach::find_field(*component, path.front());
    if (field == nullptr) {
      fail(SEMA_UNKNOWN_NAME, span, std::format("'{}' has no field '{}'; it has: {}", component->name, path.front(), component_reach::list_fields(*component)));
    }

    field_place at = {
      .object = held->field,
      .component = component,
      .field = field,
      .id = field->field_id,
      .read_only = field->read_only,
      .name = std::format("{}.{}", component->name, field->name),
    };
    /// a struct is gone into by the next name, as deep as the names go
    size_t next = 1;
    behavior_field_kind described = component_fields::kind_of(*field);
    while (described == behavior_field_kind::STRUCT) {
      if (next == path.size()) {
        fail(SEMA_BAD_VALUE, span, std::format("'{}' is a struct, not a value; name one of its fields: {}", at.name, component_reach::list_fields(*at.field)));
      }
      const field_binding_descriptor* inner = component_reach::find_field(*at.field, path[next]);
      if (inner == nullptr) {
        fail(SEMA_UNKNOWN_NAME, span, std::format("'{}' has no field '{}'; it has: {}", at.name, path[next], component_reach::list_fields(*at.field)));
      }
      at.id = component_reach::path_id(at.id, inner->field_id);
      at.read_only = at.read_only || inner->read_only;
      at.name = std::format("{}.{}", at.name, inner->name);
      at.field = inner;
      described = component_fields::kind_of(*inner);
      ++next;
    }
    if (described == behavior_field_kind::LIST) {
      fail(SEMA_NOT_SUPPORTED, span, std::format("'{}' is a list, and a list is not reached from a script yet", at.name));
    }
    const opt<command_kind> kind = kind_of_field(described);
    if (!kind.has_value()) {
      fail(SEMA_NOT_SUPPORTED, span, std::format("'{}' is of a kind a script has no value for", at.name));
    }
    at.kind = *kind;
    const std::span<const std::string> rest = path.subspan(next);
    if (rest.empty()) {
      return at;
    }

    /// one deeper: a number of a field that is a vector
    if (rest.size() > 1) {
      fail(SEMA_UNKNOWN_NAME, span, std::format("'{}.{}' is one value, and has no '{}'", at.name, rest[0], rest[1]));
    }
    if (at.kind == CMD_KIND_QUAT) {
      fail(SEMA_NOT_SUPPORTED, span, std::format("'{}' is a quat: it is kept and handed on, and its numbers are not read or changed", at.name));
    }
    const size_t parts = parts_of(at.kind);
    if (parts == 0) {
      fail(SEMA_UNKNOWN_NAME, span, std::format("'{}' is {}, which has no '{}'", at.name, kind_name(at.kind), rest[0]));
    }
    const size_t index = static_cast<size_t>(std::ranges::find(kPartNames, rest[0]) - kPartNames.begin());
    if (index >= parts) {
      fail(SEMA_UNKNOWN_NAME, span, std::format("'{}' is {}, which has {}; it has no '{}'", at.name, kind_name(at.kind), kPartLists[parts], rest[0]));
    }
    at.part = index;
    return at;
  }

  opt<command_lowering::field_place> command_lowering::field_of(const command_expr& expr) const {
    /// where a command can stand, 'name.member' alone was read as a command with no arguments
    const bool as_command = expr.kind == CMD_EXPR_CALL && !expr.member.empty() && expr.word_form && expr.operands.empty();
    if (expr.kind != CMD_EXPR_MEMBER && !as_command) {
      return std::nullopt;
    }
    return resolve_field(expr.text, expr.member, expr.path, expr.span);
  }

  /// the object, and the ids the component and the field are described under, where the
  ///  component device's rows take them
  void command_lowering::load_field_ids(const field_place& at, const source_span& span) {
    if (bus.find_device_by_name("component") == nullptr) {
      fail(SEMA_NOT_SUPPORTED, span, "this build has no 'component' driver, so a field of a component cannot be reached");
    }
    emit("set r0, [{}.{}]", data_block, at.object);
    load_bits("r1", at.component->component_id);
    load_bits("r2", at.id);
  }

  command_lowering::lowered command_lowering::read_field(const field_place& at, const source_span& span) {
    load_field_ids(at, span);
    const size_t parts = parts_of(at.kind);
    if (parts == 0) {
      emit("syscall component.get_{}", field_row(at.kind));
      const uint8_t target = take_temp(span);
      emit("mov rf, {}", reg(target));
      return { .reg = target, .kind = at.kind };
    }

    /// a vector is read whole, and one number of it taken from what was read
    const std::string place = new_place("t", parts);
    emit("set rf, {}.{}", data_block, part(place, 0));
    emit("syscall component.get_{}", field_row(at.kind));
    if (!at.part.has_value()) {
      return { .kind = at.kind, .place = place, .owned = true };
    }
    const uint8_t target = take_temp(span);
    emit("set {}, [{}.{}]", reg(target), data_block, part(place, *at.part));
    return { .reg = target, .kind = CMD_KIND_FLOAT };
  }

  /// the value is worked out first: what it calls uses the registers the row's arguments go in
  void command_lowering::write_field(const field_place& at, const command_expr& value) {
    if (at.read_only) {
      fail(SEMA_BAD_VALUE, value.span, std::format("'{}' is read and not written", at.name));
    }

    if (at.part.has_value()) {
      /// one number of a vector: the vector is read, the number changed, and the vector written
      lowered number = lower_expression(value);
      convert(number, CMD_KIND_FLOAT, value.span, std::format("'{}.{}' is a float", at.name, kPartNames[*at.part]));
      field_place whole = at;
      whole.part = std::nullopt;
      const lowered vector = read_field(whole, value.span);
      emit("write {}, {}.{}", reg(number.reg), data_block, part(vector.place, *at.part));
      release_temp();
      load_field_ids(at, value.span);
      emit("set r3, {}.{}", data_block, part(vector.place, 0));
      emit("syscall component.set_{}", field_row(at.kind));
      return;
    }

    /// a value of one enum where another's is kept is a mistake a number would hide
    if (at.field->enumeration != nullptr) {
      const std::string of = component_reach::type_name(at.field->enumeration->name);
      if (const opt<enum_constant> named = enum_value(value); named.has_value() && named->of != of) {
        fail(SEMA_BAD_VALUE, value.span, std::format("'{}' takes a value of '{}', and '{}.{}' is a value of '{}'", at.name, of, named->of, value.member, named->of));
      }
    }
    lowered given = lower_expression(value);
    convert(given, at.kind, value.span, std::format("'{}' is {}", at.name, kind_name(at.kind)));
    load_field_ids(at, value.span);
    if (parts_of(at.kind) != 0) {
      emit("set r3, {}.{}", data_block, part(given.place, 0));
    } else {
      emit("mov {}, r3", reg(given.reg));
      release_temp();
    }
    emit("syscall component.set_{}", field_row(at.kind));
  }

  /// 'v.x = ...', one number of a vector a variable holds, and 'door.transform.local_scale
  ///  = ...', a field of a component on the object one holds
  void command_lowering::assign_part(const command_stmt& stmt) {
    const command_expr& value = stmt.exprs.front();
    const variable* target = find_variable(stmt.name);
    if (target == nullptr) {
      fail(SEMA_UNKNOWN_NAME, stmt.span, std::format("'{0}' is not a variable; declare it with 'let {0} = ...'", stmt.name));
    }
    if (target->kind == CMD_KIND_STRUCT) {
      fail(SEMA_NOT_SUPPORTED, stmt.span,
           std::format("'{0}' holds a {1}, whose values are read and not changed one at a time; give '{0}' a whole new one, or keep the value in a variable of its own", stmt.name,
                       target->shape->name));
    }

    if (const size_t parts = parts_of(target->kind); parts != 0) {
      if (stmt.path.size() > 1) {
        fail(SEMA_UNKNOWN_NAME, stmt.span, std::format("'{0}.{1}' is one number of {2}, and a number has no '{3}'", stmt.name, stmt.path[0], kind_name(target->kind), stmt.path[1]));
      }
      if (target->kind == CMD_KIND_QUAT) {
        fail(SEMA_NOT_SUPPORTED, stmt.span, std::format("'{}' is a quat: it is kept and handed on, and its numbers are not changed", stmt.name));
      }
      const size_t index = static_cast<size_t>(std::ranges::find(kPartNames, stmt.path.front()) - kPartNames.begin());
      if (index >= parts) {
        fail(SEMA_UNKNOWN_NAME, stmt.span, std::format("'{}' is {}, which has {}; it has no '{}'", stmt.name, kind_name(target->kind), kPartLists[parts], stmt.path.front()));
      }
      const std::string field = part(target->field, index);
      lowered number = lower_expression(value);
      convert(number, CMD_KIND_FLOAT, value.span, std::format("'{}.{}' is a float", stmt.name, stmt.path.front()));
      emit("write {}, {}.{}", reg(number.reg), data_block, field);
      release_temp();
      return;
    }

    const opt<field_place> at = resolve_field(stmt.name, stmt.path.front(), std::span<const std::string>{ stmt.path }.subspan(1), stmt.span);
    if (!at.has_value()) {
      fail(SEMA_BAD_VALUE, stmt.span,
           std::format("'{}' is {}, which has no '{}': a vector has its numbers, x, y, z and w, and an object its components", stmt.name, kind_name(target->kind), stmt.path.front()));
    }
    write_field(*at, value);
  }

  bool command_lowering::makes_call(const command_expr& expr) const {
    if (expr.kind == CMD_EXPR_CALL || (expr.kind == CMD_EXPR_MEMBER && !expr.path.empty())) {
      return true;
    }
    /// texts are joined and compared by rows
    const bool of_texts = expr.kind == CMD_EXPR_BINARY && (expr.op == CMD_TOKEN_PLUS || expr.op == CMD_TOKEN_EQUAL_EQUAL || expr.op == CMD_TOKEN_BANG_EQUAL);
    if (of_texts && (kind_of(expr.operands[0]) == CMD_KIND_TEXT || kind_of(expr.operands[1]) == CMD_KIND_TEXT)) {
      return true;
    }
    return std::ranges::any_of(expr.operands, [this](const command_expr& operand) -> bool { return makes_call(operand); });
  }

  void command_lowering::refuse_made_text(const variable& target, const std::string& name, const command_kind given, const command_expr& value) {
    const auto outside = scopes.front().find(name);
    const bool outside_every_block = outside != scopes.front().end() && &outside->second == &target;
    if (!outside_every_block || given != CMD_KIND_TEXT || constant_text(value).has_value()) {
      return;
    }
    /// what another variable out there holds is a text the program wrote, by this same rule
    if (value.kind == CMD_EXPR_NAME) {
      const auto from = scopes.front().find(value.text);
      if (from != scopes.front().end() && find_variable(value.text) == &from->second) {
        return;
      }
    }
    fail(SEMA_NOT_SUPPORTED, value.span,
         std::format("'{}' is outside every block, and this text is made while the program runs: it holds only until the program is next entered. keep it in a variable of the function or the "
                     "handler that uses it",
                     name));
  }

  opt<command_kind> command_lowering::conversion_kind(const command_expr& call) const {
    if (!call.member.empty() || functions.contains(call.text)) {
      return std::nullopt;
    }
    if (call.text == "int" || call.text == "round") {
      return CMD_KIND_WHOLE;
    }
    if (call.text == "float") {
      return CMD_KIND_FLOAT;
    }
    return std::nullopt;
  }

  /// the only way a float is made whole: 'int' drops what is after the point, 'round' takes
  ///  the nearest. 'float' is the other way, which also happens unasked beside a float
  opt<command_lowering::lowered> command_lowering::lower_conversion(const command_expr& call, const bool want_result) {
    const opt<command_kind> made = conversion_kind(call);
    if (!made.has_value()) {
      return std::nullopt;
    }
    if (call.operands.size() != 1) {
      fail(SEMA_BAD_CALL, call.span, std::format("'{}' takes one number and was given {} argument(s)", call.text, call.operands.size()));
    }

    lowered value = lower_expression(call.operands.front());
    if (!is_number(value.kind)) {
      fail(SEMA_BAD_VALUE, call.operands.front().span, std::format("'{}' takes a number, and was given {}", call.text, kind_name(value.kind)));
    }
    if (*made == CMD_KIND_FLOAT) {
      to_float(value);
    } else if (value.kind == CMD_KIND_FLOAT) {
      emit("{} {}", call.text == "int" ? "ftoi" : "fround", reg(value.reg));
    }
    value.kind = *made;
    if (!want_result) {
      release_temp();
      return lowered{ .kind = CMD_KIND_NOTHING };
    }
    return value;
  }

  void command_lowering::to_boolean(lowered& value) {
    if (value.kind != CMD_KIND_BOOL) {
      invert(value.reg);
      invert(value.reg);
      value.kind = CMD_KIND_BOOL;
    }
  }

  void command_lowering::to_float(lowered& value) {
    if (value.kind != CMD_KIND_FLOAT) {
      emit("itof {}", reg(value.reg));
      value.kind = CMD_KIND_FLOAT;
    }
  }

  /// 0 becomes 1 and anything else becomes 0
  void command_lowering::invert(uint8_t target) {
    emit("set re, 0");
    emit("cmp {0}, re, {0}", reg(target));
  }

  void command_lowering::need_truth(const lowered& value, const source_span& span, const std::string_view where) const {
    if (value.kind == CMD_KIND_FLOAT) {
      fail(SEMA_BAD_VALUE, span, std::format("{} takes a yes or no, and was given a float; compare it with a number: 'x != 0.0'", where));
    }
    if (value.kind == CMD_KIND_NOTHING || parts_of(value.kind) != 0) {
      fail(SEMA_BAD_VALUE, span, std::format("{} takes a yes or no, and was given {}", where, kind_name(value.kind)));
    }
  }

  void command_lowering::need_fit(const command_kind have, const command_kind want, const source_span& span, const std::string& takes) const {
    if (fits(have, want)) {
      return;
    }
    const bool made_whole = have == CMD_KIND_FLOAT && (want == CMD_KIND_WHOLE || want == CMD_KIND_BOOL);
    fail(SEMA_BAD_VALUE, span,
         std::format("{}, and was given {}{}", takes, kind_name(have), made_whole ? "; 'int(x)' drops what is after the point and 'round(x)' takes the nearest whole number" : ""));
  }

  void command_lowering::adapt(const std::string_view target, const command_kind have, const command_kind want) {
    if (want == CMD_KIND_FLOAT && have != CMD_KIND_FLOAT) {
      emit("itof {}", target);
    } else if (want == CMD_KIND_BOOL && have != CMD_KIND_BOOL) {
      /// twice not: 0 stays 0 and anything else is 1
      emit("set re, 0");
      emit("cmp {0}, re, {0}", target);
      emit("cmp {0}, re, {0}", target);
    }
  }

  void command_lowering::convert(lowered& value, const command_kind want, const source_span& span, const std::string& takes) {
    need_fit(value.kind, want, span, takes);
    if (parts_of(want) == 0) {
      adapt(reg(value.reg), value.kind, want);
    }
    value.kind = want;
  }

  void command_lowering::copy_place(const std::string& from, const std::string& to, const size_t parts) {
    for (size_t i = 0; i < parts; ++i) {
      emit("set re, [{}.{}]", data_block, part(from, i));
      emit("write re, {}.{}", data_block, part(to, i));
    }
  }

  void command_lowering::store(lowered value, const std::string& field, const command_kind kind, const source_span& span, const std::string& takes) {
    convert(value, kind, span, takes);
    if (const size_t parts = parts_of(kind); parts != 0) {
      if (value.place != field) {
        copy_place(value.place, field, parts);
      }
      return;
    }
    emit("write {}, {}.{}", reg(value.reg), data_block, field);
    release_temp();
  }

  command_kind command_lowering::vector_kind(const command_expr& expr) const {
    switch (expr.operands.size()) {
      case 2: return CMD_KIND_VEC2;
      case 3: return CMD_KIND_VEC3;
      case 4: return CMD_KIND_VEC4;
      default: fail(SEMA_BAD_VALUE, expr.span, std::format("a vector has two, three or four numbers, and this has {}", expr.operands.size()));
    }
  }

  const struct_descriptor* command_lowering::struct_of(const command_expr& expr) const {
    if (expr.kind == CMD_EXPR_NAME) {
      const variable* held = find_variable(expr.text);
      return held != nullptr && held->kind == CMD_KIND_STRUCT ? held->shape : nullptr;
    }
    if (expr.kind != CMD_EXPR_CALL) {
      return nullptr;
    }
    /// a command there is no such thing as is an error where its line is lowered, not here
    try {
      /// one value of a struct, a field, a number of a vector: none of them is a row
      if (struct_part_of(expr).has_value() || field_of(expr).has_value() || vector_part(expr).has_value() || conversion_kind(expr).has_value() || enum_value(expr, true).has_value()) {
        return nullptr;
      }
      const opt<command_expr> follow = edge_command(expr);
      const call_target target = resolve(follow.has_value() ? *follow : expr);
      return target.syscall != nullptr && target.syscall->returns.kind == device_value_kind::STRUCT ? target.syscall->returns.shape : nullptr;
    } catch (const ocmd_toolchain_error&) {
      return nullptr;
    }
  }

  command_lowering::lowered command_lowering::lower_struct(const command_expr& expr) {
    if (expr.kind == CMD_EXPR_NAME) {
      const variable* held = find_variable(expr.text);
      OTHER_ASSERT(held != nullptr && held->shape != nullptr, "'{}' was taken for a variable that holds a struct", expr.text);
      return { .kind = CMD_KIND_STRUCT, .place = held->field, .shape = held->shape };
    }
    return lower_call(expr, true);
  }

  opt<command_lowering::struct_part> command_lowering::struct_part_of(const command_expr& expr) const {
    const bool as_command = expr.kind == CMD_EXPR_CALL && !expr.member.empty() && expr.word_form && expr.operands.empty();
    if (expr.kind != CMD_EXPR_MEMBER && !as_command) {
      return std::nullopt;
    }
    const variable* held = find_variable(expr.text);
    if (held == nullptr || held->kind != CMD_KIND_STRUCT) {
      return std::nullopt;
    }

    const struct_descriptor& shape = *held->shape;
    const auto value = std::ranges::find(shape.fields, std::string_view{ expr.member }, &value_descriptor::name);
    if (value == shape.fields.end()) {
      fail(SEMA_UNKNOWN_NAME, expr.span, std::format("'{}' holds a {}, which has no '{}'; it has: {}", expr.text, shape.name, expr.member, list_values(shape)));
    }
    struct_part found = { .place = value_place(held->field, value->name), .kind = kind_of_device(value->kind).value_or(CMD_KIND_WHOLE) };
    if (expr.path.empty()) {
      return found;
    }

    const size_t parts = parts_of(found.kind);
    if (expr.path.size() > 1 || parts == 0) {
      fail(SEMA_UNKNOWN_NAME, expr.span,
           std::format("'{0}.{1}' is {2}, which has no '{3}'{4}", expr.text, expr.member, kind_name(found.kind), expr.path.front(),
                       found.kind == CMD_KIND_OBJECT ? std::format("; keep it in a variable to reach its components: 'let it = {}.{}'", expr.text, expr.member) : std::string{}));
    }
    if (found.kind == CMD_KIND_QUAT) {
      fail(SEMA_NOT_SUPPORTED, expr.span, std::format("'{}.{}' is a quat: it is kept and handed on, and its numbers are not read", expr.text, expr.member));
    }
    const size_t index = static_cast<size_t>(std::ranges::find(kPartNames, expr.path.front()) - kPartNames.begin());
    if (index >= parts) {
      fail(SEMA_UNKNOWN_NAME, expr.span,
           std::format("'{}.{}' is {}, which has {}; it has no '{}'", expr.text, expr.member, kind_name(found.kind), kPartLists[parts], expr.path.front()));
    }
    found.part = index;
    return found;
  }

  opt<std::string> command_lowering::vector_part(const command_expr& expr) const {
    const bool as_command = expr.kind == CMD_EXPR_CALL && !expr.member.empty() && expr.word_form && expr.operands.empty();
    if (expr.kind != CMD_EXPR_MEMBER && !as_command) {
      return std::nullopt;
    }
    const variable* held = find_variable(expr.text);
    if (held == nullptr || parts_of(held->kind) == 0) {
      return std::nullopt;
    }
    if (held->kind == CMD_KIND_QUAT) {
      fail(SEMA_NOT_SUPPORTED, expr.span, std::format("'{}' is a quat: it is kept and handed on, and its numbers are not read", expr.text));
    }

    const size_t index = static_cast<size_t>(std::ranges::find(kPartNames, expr.member) - kPartNames.begin());
    if (index >= parts_of(held->kind)) {
      fail(SEMA_UNKNOWN_NAME, expr.span, std::format("'{}' is {}, which has {}; it has no '{}'", expr.text, kind_name(held->kind), kPartLists[parts_of(held->kind)], expr.member));
    }
    return part(held->field, index);
  }

  /// has to say what lower_expression will give, with nothing written. a name not known yet
  ///  is a whole number here, and where it is lowered the two are held to each other
  command_kind command_lowering::kind_of(const command_expr& expr) const {
    if (enum_value(expr, true).has_value()) {
      return CMD_KIND_WHOLE;
    }

    switch (expr.kind) {
      case CMD_EXPR_DECIMAL: return CMD_KIND_FLOAT;
      case CMD_EXPR_VECTOR: return vector_kind(expr);
      case CMD_EXPR_STRING: return CMD_KIND_TEXT;
      case CMD_EXPR_BOOL: return CMD_KIND_BOOL;

      case CMD_EXPR_NAME: {
        const variable* held = find_variable(expr.text);
        if (held == nullptr) {
          return CMD_KIND_WHOLE;
        }
        return held->constant_text.has_value() ? CMD_KIND_TEXT : held->kind;
      }

      case CMD_EXPR_UNARY: {
        if (expr.op == CMD_TOKEN_BANG) {
          return CMD_KIND_BOOL;
        }
        const command_kind inner = kind_of(expr.operands.front());
        return inner == CMD_KIND_BOOL ? CMD_KIND_WHOLE : inner;
      }

      case CMD_EXPR_BINARY: {
        if (expr.op == CMD_TOKEN_PERCENT) {
          return CMD_KIND_WHOLE;
        }
        if (expr.op != CMD_TOKEN_PLUS && expr.op != CMD_TOKEN_MINUS && expr.op != CMD_TOKEN_STAR && expr.op != CMD_TOKEN_SLASH) {
          return CMD_KIND_BOOL;
        }
        const command_kind left = kind_of(expr.operands[0]);
        const command_kind right = kind_of(expr.operands[1]);
        if (expr.op == CMD_TOKEN_PLUS && (left == CMD_KIND_TEXT || right == CMD_KIND_TEXT)) {
          return CMD_KIND_TEXT;
        }
        if (parts_of(left) != 0) {
          return left;
        }
        if (parts_of(right) != 0) {
          return right;
        }
        return left == CMD_KIND_FLOAT || right == CMD_KIND_FLOAT ? CMD_KIND_FLOAT : CMD_KIND_WHOLE;
      }

      case CMD_EXPR_CALL:
      case CMD_EXPR_MEMBER: {
        /// a field or a command there is no such thing as is an error where its line is
        ///  lowered, not here
        try {
          if (const opt<struct_part> held = struct_part_of(expr); held.has_value()) {
            return held->part.has_value() ? CMD_KIND_FLOAT : held->kind;
          }
          if (const opt<field_place> at = field_of(expr); at.has_value()) {
            return at->part.has_value() ? CMD_KIND_FLOAT : at->kind;
          }
        } catch (const ocmd_toolchain_error&) {
          return CMD_KIND_WHOLE;
        }
        if (vector_part(expr).has_value()) {
          return CMD_KIND_FLOAT;
        }
        if (expr.kind == CMD_EXPR_MEMBER) {
          return CMD_KIND_WHOLE;
        }
        if (const opt<command_kind> made = conversion_kind(expr); made.has_value()) {
          return *made;
        }
        try {
          const opt<command_expr> follow = edge_command(expr);
          const call_target target = resolve(follow.has_value() ? *follow : expr);
          if (target.function != nullptr) {
            return target.function->kind;
          }
          return kind_of_device(target.syscall->returns.kind).value_or(CMD_KIND_WHOLE);
        } catch (const ocmd_toolchain_error&) {
          return CMD_KIND_WHOLE;
        }
      }

      default: return CMD_KIND_WHOLE;
    }
  }

  /// 'Log.DEBUG': a script's own enum, where a value is its place in the declaration, or
  ///  one of the engine's. a driver of the same name is the driver
  opt<command_lowering::enum_constant> command_lowering::enum_value(const command_expr& expr, bool quiet) const {
    /// where a command can stand, 'name.member' alone was read as a command with no arguments
    const bool as_command = expr.kind == CMD_EXPR_CALL && !expr.member.empty() && expr.word_form && expr.operands.empty();
    if ((expr.kind != CMD_EXPR_MEMBER && !as_command) || !expr.path.empty() || bus.find_device_by_name(expr.text) != nullptr) {
      return std::nullopt;
    }

    std::string values;
    if (const auto own = options.enums.find(expr.text); own != options.enums.end()) {
      const auto found = std::ranges::find(own->second, expr.member);
      if (found != own->second.end()) {
        return enum_constant{ .of = expr.text, .value = static_cast<uint64_t>(found - own->second.begin()) };
      }
      for (const std::string& value : own->second) {
        values += std::format("{}{}", values.empty() ? "" : ", ", value);
      }
    } else if (const enum_descriptor* engine = bus.find_enum(expr.text); engine != nullptr) {
      for (const enum_value_descriptor& value : engine->values) {
        if (value.name == expr.member) {
          return enum_constant{ .of = expr.text, .value = value.value };
        }
        values += std::format("{}{}", values.empty() ? "" : ", ", value.name);
      }
    } else if (const opt<component_reach::script_enum> described = component_reach::find_enum(expr.text); described.has_value()) {
      /// an enum a described component's field is of, named as Lua names it
      if (const component_reach::script_enum_value* value = described->find(expr.member); value != nullptr) {
        return enum_constant{ .of = expr.text, .value = static_cast<uint64_t>(value->number) };
      }
      for (const component_reach::script_enum_value& value : described->values) {
        values += std::format("{}{}", values.empty() ? "" : ", ", value.name);
      }
    } else {
      return std::nullopt;
    }
    if (quiet) {
      return std::nullopt;
    }
    fail(SEMA_UNKNOWN_NAME, expr.span, std::format("the enum '{}' has no value '{}'; it has: {}", expr.text, expr.member, values));
  }

  /// lookup order: this file's functions, the other files' functions, then the drivers
  command_lowering::call_target command_lowering::resolve(const command_expr& call) const {
    if (call.member.empty()) {
      if (const auto function = functions.find(call.text); function != functions.end()) {
        return { .symbol = std::format("f_{}", call.text), .param_count = function->second.param_count, .function = &function->second };
      }
    }

    const command_device* device = bus.find_device_by_name(call.text);
    if (device == nullptr) {
      fail(SEMA_UNKNOWN_NAME, call.span,
           call.member.empty() ? std::format("'{}' is not a function in this build and not a driver", call.text) : std::format("'{}' is not a driver, nor an enum", call.text));
    }

    /// in 'driver word word' the first word is the verb when the driver has a command of that name
    std::string verb = call.member;
    size_t first_argument = 0;
    if (verb.empty()) {
      if (!call.word_form || call.operands.empty() || call.operands.front().kind != CMD_EXPR_NAME) {
        fail(SEMA_BAD_CALL, call.span, std::format("'{}' is a driver; name one of its commands: {}", call.text, list_functions(*device)));
      }
      verb = call.operands.front().text;
      first_argument = 1;
    }
    std::ranges::replace(verb, '-', '_');

    for (const function_descriptor& function : device->functions()) {
      if (function.name == verb) {
        return { .syscall = &function, .symbol = std::format("{}.{}", device->device_name(), function.name), .first_argument = first_argument };
      }
    }
    fail(SEMA_UNKNOWN_NAME, call.span, std::format("driver '{}' has no command '{}'; it has: {}", call.text, verb, list_functions(*device)));
  }

  /// a command handed a variable that holds an edge: 'scene change door' is the one there is,
  ///  and it is the command that follows that edge and no other way to the same scene
  opt<command_expr> command_lowering::edge_command(const command_expr& call) const {
    const auto holds_edge = [this](const command_expr& operand) -> bool {
      const variable* held = operand.kind == CMD_EXPR_NAME ? find_variable(operand.text) : nullptr;
      return held != nullptr && held->edge.has_value();
    };
    const auto found = std::ranges::find_if(call.operands, holds_edge);
    if (found == call.operands.end()) {
      return std::nullopt;
    }

    const call_target target = resolve(call);
    const bool its_only_argument = call.operands.size() == target.first_argument + 1 && found == call.operands.begin() + static_cast<std::ptrdiff_t>(target.first_argument);
    if (target.symbol != "scene.change" || !its_only_argument) {
      fail(SEMA_BAD_CALL, found->span, std::format("'{}' is a way between two scenes; it can be given to 'scene change', 'on exit' and 'on enter' and to nothing else", found->text));
    }

    const std::pair<size_t, size_t> edge = *find_variable(found->text)->edge;
    command_expr follow = { .kind = CMD_EXPR_CALL, .span = call.span, .text = "scene", .member = "follow" };
    follow.operands.push_back({ .kind = CMD_EXPR_STRING, .span = found->span, .text = texts[edge.first].text });
    follow.operands.push_back({ .kind = CMD_EXPR_STRING, .span = found->span, .text = texts[edge.second].text });
    return follow;
  }

  /// one script argument per parameter, and one register: a text is one value, and a vector
  ///  is handed over as where it is
  ostd::vector<command_lowering::machine_argument> command_lowering::match_arguments(const command_expr& call, const call_target& target) const {
    const std::span<const command_expr> sources = std::span<const command_expr>{ call.operands }.subspan(target.first_argument);
    ostd::vector<machine_argument> arguments;

    if (target.syscall == nullptr) {
      if (sources.size() != target.param_count) {
        fail(SEMA_BAD_CALL, call.span, std::format("'{}' takes {} argument(s) and was given {}", call.text, target.param_count, sources.size()));
      }
      for (size_t i = 0; i < sources.size(); ++i) {
        const command_kind want = target.function != nullptr && i < target.function->params.size() ? target.function->params[i] : CMD_KIND_WHOLE;
        arguments.push_back({ .source = &sources[i], .want = want, .takes = std::format("'{}' takes {} as argument {}", call.text, kind_name(want), i + 1) });
      }
      return arguments;
    }

    const std::span<const value_descriptor> params = target.syscall->params;
    if (params.size() != sources.size() || params.size() > kMaxArguments) {
      fail(SEMA_BAD_CALL, call.span, std::format("'{}' takes {} and was given {}", target.symbol, describe_parameters(*target.syscall), sources.size()));
    }
    for (size_t p = 0; p < params.size(); ++p) {
      const opt<command_kind> want = kind_of_device(params[p].kind);
      if (!want.has_value()) {
        fail(SEMA_NOT_SUPPORTED, sources[p].span, std::format("'{}' takes a {} as its {}, which a program cannot make yet", target.symbol, device_value_kind_name(params[p].kind), params[p].name));
      }
      if (params[p].names_function) {
        const auto named_function = sources[p].kind == CMD_EXPR_NAME && find_variable(sources[p].text) == nullptr ? functions.find(sources[p].text) : functions.end();
        if (named_function == functions.end()) {
          fail(SEMA_BAD_CALL, sources[p].span, std::format("'{}' takes the bare name of a function of the script as its {}", target.symbol, params[p].name));
        }
        if (named_function->second.param_count != 0) {
          fail(SEMA_BAD_CALL, sources[p].span, std::format("'{}' calls its {} with nothing, and '{}' takes {} argument(s)", target.symbol, params[p].name, sources[p].text, named_function->second.param_count));
        }
        arguments.push_back({ .source = &sources[p], .want = *want, .takes = std::format("'{}' takes a function as its {}", target.symbol, params[p].name), .function_name = true });
        continue;
      }
      /// a value of one enum where another's is taken is a mistake a number would hide
      const opt<enum_constant> named = enum_value(sources[p]);
      if (named.has_value() && !params[p].enum_name.empty() && named->of != params[p].enum_name) {
        fail(SEMA_BAD_CALL, sources[p].span,
             std::format("'{}' takes a value of '{}' as its {}, and '{}.{}' is a value of '{}'", target.symbol, params[p].enum_name, params[p].name, named->of, sources[p].member, named->of));
      }
      arguments.push_back({ .source = &sources[p], .want = *want, .takes = std::format("'{}' takes {} as its {}", target.symbol, kind_name(*want), params[p].name) });
    }
    return arguments;
  }

  void command_lowering::load_argument(const std::string_view target, const machine_argument& argument) {
    const command_expr& source = *argument.source;
    if (argument.function_name) {
      load_text(target, intern(source.text));
      return;
    }
    if (!argument.place.empty()) {
      emit("set {}, {}.{}", target, data_block, part(argument.place, 0));
      return;
    }
    if (!argument.spill.empty()) {
      emit("set {}, [{}.{}]", target, data_block, argument.spill);
      return;
    }
    if (load_literal(target, source, argument.want, argument.takes)) {
      return;
    }

    const variable* held = source.kind == CMD_EXPR_NAME ? find_variable(source.text) : nullptr;
    if (held != nullptr && !held->edge.has_value() && parts_of(held->kind) == 0) {
      need_fit(held->kind, argument.want, source.span, argument.takes);
      emit("set {}, [{}.{}]", target, data_block, held->field);
      adapt(target, held->kind, argument.want);
      return;
    }
    lowered value = lower_expression(source);
    convert(value, argument.want, source.span, argument.takes);
    emit("mov {}, {}", reg(value.reg), target);
    release_temp();
  }

  command_lowering::lowered command_lowering::lower_call(const command_expr& call, bool want_result) {
    /// a call gets its own column, so two commands on one line can be told apart
    const origin_scope origin(*this, call.span.start);
    if (const opt<lowered> converted = lower_conversion(call, want_result); converted.has_value()) {
      return *converted;
    }
    if (const opt<command_expr> follow = edge_command(call); follow.has_value()) {
      return lower_call(*follow, want_result);
    }
    if (enum_value(call, true).has_value()) {
      fail(SEMA_BAD_CALL, call.span, std::format("'{}.{}' is a value of an enum, not a command; on a line of its own it does nothing", call.text, call.member));
    }
    const call_target target = resolve(call);
    ostd::vector<machine_argument> arguments = match_arguments(call, target);

    /// a call inside one argument would overwrite the argument registers already filled, so
    ///  when any argument makes a call each one is worked out in order and kept in a field.
    ///  a vector is in its fields before any register is filled, whatever the others are
    const bool any_call = std::ranges::any_of(arguments, [this](const machine_argument& argument) -> bool { return makes_call(*argument.source); });
    for (machine_argument& argument : arguments) {
      const command_expr& source = *argument.source;
      if (const size_t parts = parts_of(argument.want); parts != 0) {
        lowered value = lower_expression(source);
        convert(value, argument.want, source.span, argument.takes);
        argument.place = value.place;
        /// a variable is handed over as it is, unless a later argument's call could change it
        if (any_call && !value.owned) {
          argument.place = new_place("t", parts);
          copy_place(value.place, argument.place, parts);
        }
        continue;
      }
      if (!any_call || argument.function_name || is_plain_literal(source) || constant_text(source).has_value() || enum_value(source, true).has_value()) {
        continue;
      }
      lowered value = lower_expression(source);
      convert(value, argument.want, source.span, argument.takes);
      argument.spill = new_field("t");
      emit("write {}, {}.{}", reg(value.reg), data_block, argument.spill);
      release_temp();
    }

    /// a script function uses r8 and up for its own expressions; a syscall leaves them alone
    ostd::vector<std::string> saved;
    if (target.syscall == nullptr) {
      for (uint8_t temp = 0; temp < live_temps; ++temp) {
        saved.push_back(new_field("t"));
        emit("write {}, {}.{}", reg(kFirstTemp + temp), data_block, saved.back());
      }
    }

    for (size_t i = 0; i < arguments.size(); ++i) {
      load_argument(reg(i), arguments[i]);
    }

    std::string given;
    const struct_descriptor* given_shape = nullptr;
    if (target.syscall != nullptr) {
      /// a row writes a vector where rf says, so it is told where even when the answer is not kept
      if (const size_t parts = device_value_parts(target.syscall->returns.kind); parts != 0) {
        given = new_place("t", parts);
        emit("set rf, {}.{}", data_block, part(given, 0));
      } else if (target.syscall->returns.kind == device_value_kind::STRUCT) {
        /// and a struct, into as many fields as its values take
        given_shape = target.syscall->returns.shape;
        OTHER_ASSERT(given_shape != nullptr && !given_shape->fields.empty(), "'{}' gives a struct and does not say which", target.symbol);
        given = new_struct_place("t", *given_shape);
        emit("set rf, {}.{}", data_block, part(value_place(given, given_shape->fields.front().name), 0));
      }
      /// a device reads nothing out of rflag and always writes its status there
      emit("syscall {}", target.symbol);
    } else {
      emit("call {}", target.symbol);
      if (!current_function.empty()) {
        calls[current_function].push_back(call.text);
      }
    }

    for (size_t temp = 0; temp < saved.size(); ++temp) {
      emit("set {}, [{}.{}]", reg(kFirstTemp + temp), data_block, saved[temp]);
    }

    if (!want_result) {
      return { .kind = CMD_KIND_NOTHING };
    }
    command_kind kind = CMD_KIND_WHOLE;
    if (target.syscall != nullptr) {
      const opt<command_kind> made = kind_of_device(target.syscall->returns.kind);
      if (made == CMD_KIND_NOTHING) {
        fail(SEMA_BAD_CALL, call.span, std::format("'{}' does not give back a value", target.symbol));
      }
      if (!made.has_value()) {
        fail(SEMA_NOT_SUPPORTED, call.span, std::format("'{}' gives back a {}, which a program cannot hold yet", target.symbol, device_value_kind_name(target.syscall->returns.kind)));
      }
      kind = *made;
    } else if (target.function != nullptr) {
      kind = target.function->kind;
    }

    if (kind == CMD_KIND_STRUCT) {
      return { .kind = kind, .place = given, .owned = true, .shape = given_shape };
    }
    const size_t parts = parts_of(kind);
    if (parts == 0) {
      const uint8_t result = take_temp(call.span);
      emit("mov rf, {}", reg(result));
      return { .reg = result, .kind = kind };
    }
    if (target.syscall != nullptr) {
      return { .kind = kind, .place = given, .owned = true };
    }
    /// a function leaves a vector in its own fields and gives their address: it is taken out
    ///  before anything else is called
    const std::string place = new_place("t", parts);
    for (size_t p = 0; p < parts; ++p) {
      emit("peek rf, re");
      emit("write re, {}.{}", data_block, part(place, p));
      if (p + 1 < parts) {
        emit("add rf, 8");
      }
    }
    return { .kind = kind, .place = place, .owned = true };
  }

}  // namespace other
