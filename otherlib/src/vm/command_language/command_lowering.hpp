/**
 * \file vm/command_language/command_lowering.hpp
 **/
#ifndef OTHERLIB_VM_COMMAND_LANGUAGE_COMMAND_LOWERING_HPP
#define OTHERLIB_VM_COMMAND_LANGUAGE_COMMAND_LOWERING_HPP

#include <span>

#include "data-structures/std_container.hpp"

#include "vm/command_language/command_ast.hpp"
#include "vm/vm_function.hpp"

namespace other {

  class command_bus;
  class diagnostic_engine;
  struct component_binding_descriptor;
  struct field_binding_descriptor;

  /// what a value is, as the compiler knows it. a value whose kind is not said is a whole number
  enum command_kind : uint8_t {
    /// signed, 64 bits
    CMD_KIND_WHOLE,
    /// a number with a point, 64 bits in the VM
    CMD_KIND_FLOAT,
    CMD_KIND_BOOL,
    CMD_KIND_TEXT,
    CMD_KIND_OBJECT,
    CMD_KIND_ASSET,
    CMD_KIND_VEC2,
    CMD_KIND_VEC3,
    CMD_KIND_VEC4,
    /// kept and handed on, and not worked with
    CMD_KIND_QUAT,
    /// what a row gives as several values under names: kept in a variable, and read by them
    CMD_KIND_STRUCT,
    /// what a command that gives nothing back gives
    CMD_KIND_NOTHING,
  };

  /// a function another file of the same build defines
  struct command_function_signature {
    std::string name;
    size_t param_count = 0;
    /// as they were written: the kind of what it gives back, and of each parameter. empty
    ///  for one left unsaid
    std::string kind = "";
    ostd::vector<std::string> param_kinds = {};
  };

  struct command_hook_record {
    /// pre_load and the like, or the engine event's name
    std::string name;
    bool engine_event = false;
    /// the OASM block that holds the handler
    std::string block;
    std::string unit;
    /// not a handler: the statements outside every function of a project's main file
    bool main = false;
    /// a handler of a change of scene: which side of it, the scene left or entered, and,
    ///  when it is for one edge, the scene at that edge's other end
    command_scene_moment moment = CMD_SCENE_MOMENT_NONE;
    std::string scene;
    std::string other;
    /// a handler of an event that names what it is handed: the kind it takes each as,
    ///  and what it calls each
    ostd::vector<device_value_kind> takes = {};
    ostd::vector<std::string> take_names = {};
    source_location at = {};
  };

  /// a way between two scenes that a file names. the build of a project holds each to the
  ///  edges the project has
  struct command_edge_record {
    std::string from;
    std::string to;
    std::string unit;
    source_location at = {};
  };

  struct command_lowering_options {
    /// the statements outside functions become the program's entry. in any other file they
    ///  are not run, which is a warning, or an error when strict is set
    bool entry_unit = true;
    bool strict = false;
    /// a project's main file: the statements outside its functions become a block the
    ///  engine calls when the project has loaded, and that comes back
    bool main_unit = false;

    /// what the generated names carry. empty means the file's own name, as unit_stem gives it
    std::string stem = "";

    /// for a 'let' given a file of declarations: the file's name in the build, and the name
    ///  of the asset it declares
    ostd::unordered_map<std::string, std::string> included = {};

    /// the enums the other files of the build declare, each with its values in order
    ostd::unordered_map<std::string, ostd::vector<std::string>> enums = {};
  };

  struct command_lowering_result {
    /// one OASM unit; empty unless success
    std::string oasm;
    /// for each line of oasm, in order, the place in the .ocmd file it was made from; line 0
    ///  for a line that stands for no statement, such as a block's name or a data field
    ostd::vector<source_location> origins;
    ostd::vector<command_hook_record> hooks;
    /// every edge the file gives a variable or a handler
    ostd::vector<command_edge_record> edges;
    bool success = false;
  };

  /// turns one parsed .ocmd file into OASM text. every variable is an 8-byte data field, and a
  ///  vector as many of them as it has numbers, so the registers only ever hold the pieces of
  ///  one expression
  class command_lowering {
   public:
    /// commands resolve against the devices on bus, so it must hold what the loading driver registers
    command_lowering(const command_bus& bus, std::string_view unit_name, std::span<const command_function_signature> imported, command_lowering_options options = {});

    command_lowering_result lower(const command_file& file, diagnostic_engine* diag);

    /// the file name's stem, with anything OASM cannot hold in a name turned into '_'
    static std::string unit_stem(std::string_view unit_name);

    /// the same for the whole name, folders included: 'assets/vm/a/util.ocmd' gives 'assets_vm_a_util'
    static std::string unit_path_stem(std::string_view unit_name);
    /// a data field holding text, as a line of OASM. the assembler's strings cannot hold their
    ///  own quote, a line break or an escape; a text with one of those is written as bytes
    static std::string text_field(std::string_view name, const std::string& text);

    /// the kind a word names where a kind is written: 'float', 'vec3'. none for any other word
    static opt<command_kind> kind_from_word(std::string_view word);
    static std::string_view kind_name(command_kind kind);

   private:
    struct variable {
      /// a vector's and a quaternion's is the name its fields share: 'p0_name', 'p1_name'
      std::string field;
      command_kind kind = CMD_KIND_WHOLE;
      /// set for a file-level 'let name = "text"': the name stands for that text and has no field
      opt<size_t> constant_text = std::nullopt;
      /// set for a file-level 'let name = "A" |> "B"': the texts of the two scenes. no field
      opt<std::pair<size_t, size_t>> edge = std::nullopt;
      /// a struct's: what its values are. each is in fields of its own, under field and its name
      const struct_descriptor* shape = nullptr;
    };

    struct pooled_text {
      std::string text;
      /// some use needs the address and length as one value
      bool packed = false;
    };

    /// a value worked out. one value is in a register, taken with take_temp. a vector and a
    ///  quaternion are in fields, and hold no register
    struct lowered {
      uint8_t reg = 0;
      /// BOOL is known to hold 0 or 1
      command_kind kind = CMD_KIND_WHOLE;
      /// a vector and a quaternion: the name its fields share
      std::string place = "";
      /// nothing else names those fields, so a new variable can take them as its own
      bool owned = false;
      /// a struct's, which is in fields as a vector is
      const struct_descriptor* shape = nullptr;
    };

    /// 'hit.point', 'hit.point.y': one value of a struct a variable holds
    struct struct_part {
      /// the name its fields share, as a vector's do; a value of one field has one
      std::string place;
      command_kind kind = CMD_KIND_WHOLE;
      /// one number of a value that is a vector
      opt<size_t> part = std::nullopt;
    };

    struct function_info {
      size_t param_count = 0;
      command_kind kind = CMD_KIND_WHOLE;
      ostd::vector<command_kind> params = {};
    };

    /// sets current_origin for a scope and puts back what it was, so the lines a statement
    ///  writes after one nested inside it are counted as its own again
    class origin_scope {
     public:
      origin_scope(command_lowering& lowering, const source_location& origin)
          : lowering(lowering), outer(lowering.current_origin) {
        lowering.current_origin = origin;
      }
      ~origin_scope() { lowering.current_origin = outer; }
      origin_scope(const origin_scope&) = delete;
      origin_scope& operator=(const origin_scope&) = delete;

     private:
      command_lowering& lowering;
      source_location outer;
    };

    struct loop_labels {
      std::string top;
      std::string end;
    };

    struct call_target {
      const function_descriptor* syscall = nullptr;
      /// 'device.function', or the block of a script function
      std::string symbol;
      /// a command's first word when it was the verb
      size_t first_argument = 0;
      size_t param_count = 0;
      /// a script function's
      const function_info* function = nullptr;
    };

    /// 'door.transform.local_position.y': a field of a component on the object a variable
    ///  holds, as the components are described
    struct field_place {
      /// the field of the variable that holds the object
      std::string object;
      const component_binding_descriptor* component = nullptr;
      /// the last one of the way down: a field of the component, or of a struct inside it
      const field_binding_descriptor* field = nullptr;
      /// the number of the way down, which the component device's rows take
      uint64_t id = 0;
      /// it is, or a struct it is inside is
      bool read_only = false;
      /// what the field is to a script
      command_kind kind = CMD_KIND_WHOLE;
      /// one number of a field that is a vector
      opt<size_t> part = std::nullopt;
      /// 'transform.local_position', for an error
      std::string name;
    };

    struct machine_argument {
      const command_expr* source = nullptr;
      /// the field its value waits in when another argument makes a call
      std::string spill;
      /// the same for a vector: the fields it is in
      std::string place;
      command_kind want = CMD_KIND_WHOLE;
      /// for an error: "'scene.find_object' takes a text as its name"
      std::string takes;
      /// the bare name of a function of the script's, handed over as its name
      bool function_name = false;
    };

    [[noreturn]] void fail(vm_error_code code, const source_span& span, const std::string& message) const;
    void report(diagnostic_severity severity, vm_error_code code, const source_span& span, const std::string& message);
    template <typename Fn>
    void guarded(Fn&& item);
    void reset_item();

    template <typename... Args>
    void emit(std::format_string<Args...> format, Args&&... args) {
      add_line(std::format("  {}", std::format(format, std::forward<Args>(args)...)), current_origin);
    }
    std::string new_label() { return std::format("l_{}", next_label++); }
    void place_label(const std::string& label) { add_line(std::format("@{}:", label), current_origin); }
    /// every line of code goes through here, so code and code_origins stay the same length
    void add_line(std::string line, const source_location& origin = {}) {
      code.push_back(std::move(line));
      code_origins.push_back(origin);
    }
    std::string new_field(std::string_view prefix, std::string_view name = "");
    /// fields one after the other for a vector's numbers. gives the name they share
    std::string new_place(std::string_view prefix, size_t parts, std::string_view name = "");
    uint8_t take_temp(const source_span& span);
    void release_temp() { --live_temps; }
    /// gives back the register a value holds, if it holds one
    void release(const lowered& value);

    size_t intern(const std::string& text);
    opt<size_t> constant_text(const command_expr& expr);
    const variable* find_variable(const std::string& name) const;
    void load_integer(std::string_view target, uint64_t value, const source_span& span);
    /// any 64 bits: a whole number below zero, a decimal
    void load_bits(std::string_view target, uint64_t bits);
    void load_text(std::string_view target, size_t text);
    /// a literal into a register as the kind a place takes: a whole number is written as a
    ///  decimal where a decimal is taken. false for what is no literal of one value
    bool load_literal(std::string_view target, const command_expr& source, command_kind want, const std::string& takes);

    void declare_function(const command_function& function);
    void declare_file_variable(const command_stmt& stmt);
    void lower_function(const command_function& function);
    /// what a block is handed in a register becomes a variable of the block's own
    void take_parameter(size_t index, const std::string& name, command_kind kind, const source_span& span, std::string_view of);
    void lower_hook(const command_hook& hook, ostd::vector<command_hook_record>& records);
    void lower_file_statements(const command_file& file);
    void check_recursion(const command_file& file);
    /// the unit's text, and for each of its lines where it came from
    std::string assemble(ostd::vector<source_location>& origins) const;

    void lower_block(std::span<const command_stmt> statements);
    void lower_statement(const command_stmt& stmt);
    void lower_let(const command_stmt& stmt);
    void lower_condition(const command_expr& condition, const std::string& false_label);

    lowered lower_expression(const command_expr& expr);
    /// a whole number written out is written as a decimal when the other side is one
    lowered lower_operand(const command_expr& expr, bool decimal);
    lowered lower_unary(const command_expr& expr);
    lowered lower_binary(const command_expr& expr);
    lowered lower_vector_binary(const command_expr& expr, const lowered& left, const lowered& right);
    lowered lower_vector_literal(const command_expr& expr);
    /// '+' with a text on either side: each side as a text, and the two as one
    lowered lower_join(const command_expr& expr);
    lowered text_of(const command_expr& source);
    /// a row the compiler calls for what a line means. each argument is one value in the
    ///  register it was worked out in, taken in order and with nothing taken since
    lowered call_row(std::string_view device, std::string_view row, std::span<const lowered> arguments, command_kind gives, const source_span& span);

    /// none when the head is no variable that holds an object and nothing follows the
    ///  member. a component or a field there is not, and one a script cannot hold, stop it
    opt<field_place> resolve_field(const std::string& head, const std::string& member, std::span<const std::string> path, const source_span& span) const;
    /// the same for an expression, in either form 'name.member' is read in
    opt<field_place> field_of(const command_expr& expr) const;
    lowered read_field(const field_place& at, const source_span& span);
    void write_field(const field_place& at, const command_expr& value);
    void assign_part(const command_stmt& stmt);
    void load_field_ids(const field_place& at, const source_span& span);
    /// whether working it out calls something, which uses the registers arguments go in
    bool makes_call(const command_expr& expr) const;
    /// a text made while the program runs holds until the program is next entered, so
    ///  nothing that outlives that can be given one
    void refuse_made_text(const variable& target, const std::string& name, command_kind given, const command_expr& value);
    /// 'int(x)', 'round(x)', 'float(x)'. none for a call that is none of them
    opt<lowered> lower_conversion(const command_expr& call, bool want_result);
    void to_boolean(lowered& value);
    void to_float(lowered& value);
    void invert(uint8_t reg);
    /// stops with an error for what is not yes or no and cannot stand for it: a decimal, a vector
    void need_truth(const lowered& value, const source_span& span, std::string_view where) const;
    /// stops with what a place takes and what it was given, for a kind that cannot go there
    void need_fit(command_kind have, command_kind want, const source_span& span, const std::string& takes) const;
    /// makes what a register holds the kind a place takes. the kinds are known to fit
    void adapt(std::string_view target, command_kind have, command_kind want);
    /// both of those, for a value worked out
    void convert(lowered& value, command_kind want, const source_span& span, const std::string& takes);
    void copy_place(const std::string& from, const std::string& to, size_t parts);
    /// puts a value where a variable keeps its own, as the variable's kind
    void store(lowered value, const std::string& field, command_kind kind, const source_span& span, const std::string& takes);

    /// what kind lowering an expression will give. for a variable outside every block, whose
    ///  fields are made before the code that gives it its value
    command_kind kind_of(const command_expr& expr) const;
    /// '[x, y, z]': the kind its count of numbers makes it
    command_kind vector_kind(const command_expr& expr) const;
    /// what 'int', 'round' and 'float' give. none for a call that is none of them, and for
    ///  a function of the build with one of those names
    opt<command_kind> conversion_kind(const command_expr& call) const;
    /// 'v.x': the field of a vector variable's part. none for anything else
    opt<std::string> vector_part(const command_expr& expr) const;

    /// what struct an expression gives: a variable that holds one, or a row that gives one.
    ///  none for anything else
    const struct_descriptor* struct_of(const command_expr& expr) const;
    /// the same, worked out: where the struct is. only for what struct_of names
    lowered lower_struct(const command_expr& expr);
    /// none when the head is no variable that holds a struct. a name the struct has not stops it
    opt<struct_part> struct_part_of(const command_expr& expr) const;
    /// fields one after the other for each of a struct's values. gives the name they share
    std::string new_struct_place(std::string_view prefix, const struct_descriptor& shape, std::string_view name = "");
    void copy_struct(const std::string& from, const std::string& to, const struct_descriptor& shape);
    command_kind kind_from(const std::string& word, const source_span& span, std::string_view of) const;

    /// a value of an enum, as it was written: which enum, and its number
    struct enum_constant {
      std::string of;
      uint64_t value = 0;
    };
    /// none for what is not written as one, or names no enum. a value the enum has not is
    ///  an error, unless quiet
    opt<enum_constant> enum_value(const command_expr& expr, bool quiet = false) const;

    call_target resolve(const command_expr& call) const;
    opt<command_expr> edge_command(const command_expr& call) const;
    ostd::vector<machine_argument> match_arguments(const command_expr& call, const call_target& target) const;
    void load_argument(std::string_view target, const machine_argument& argument);
    /// its kind is NOTHING, and it holds no register, when no result was wanted
    lowered lower_call(const command_expr& call, bool want_result);

    const command_bus& bus;
    std::string unit;
    std::string stem;
    std::string data_block;
    command_lowering_options options;
    diagnostic_engine* diagnostics = nullptr;
    bool failed = false;

    ostd::vector<std::string> data;
    ostd::vector<std::string> code;
    ostd::vector<source_location> code_origins;
    /// what the lines being written are for: the statement, or the call inside it
    source_location current_origin = {};
    ostd::vector<pooled_text> texts;
    /// a number too large for an instruction is a field, and one field wherever it is used
    ostd::unordered_map<uint64_t, std::string> constants;
    ostd::vector<command_edge_record> named_edges;
    ostd::vector<ostd::unordered_map<std::string, variable>> scopes;
    ostd::unordered_map<std::string, function_info> functions;
    /// script function -> the script functions it calls
    ostd::unordered_map<std::string, ostd::vector<std::string>> calls;
    ostd::vector<loop_labels> loops;

    std::string current_function;
    /// what the function being lowered gives back, for a vector the fields it leaves it in,
    ///  and how an error says it
    command_kind current_kind = CMD_KIND_WHOLE;
    std::string current_result;
    std::string current_gives;
    bool in_function = false;
    size_t next_label = 0;
    size_t next_field = 0;
    uint8_t live_temps = 0;
  };

}  // namespace other

#endif  // OTHERLIB_VM_COMMAND_LANGUAGE_COMMAND_LOWERING_HPP
