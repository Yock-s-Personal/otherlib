/**
 * \file vm/command_files/oasm_parser.cpp
 **/
#include "vm/command_files/oasm_parser.hpp"

#include <ranges>
#include <span>

#include "core/enum_formatter.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "vm/command_files/code_block.hpp"
#include "vm/command_files/compiler_error.hpp"
#include "vm/command_files/parsing_utils.hpp"
#include "vm/command_files/token.hpp"
#include "vm/diagnostics/diagnostic_engine.hpp"
#include "vm/diagnostics/error_codes.hpp"
#include "vm/diagnostics/oasm_error_sink.hpp"
#include "vm/diagnostics/ocmd_errors.hpp"
#include "vm/diagnostics/vm_diagnostic.hpp"
#include "vm/instruction.hpp"
#include "vm/opcode.hpp"
#include "vm/other_device.hpp"

namespace other {

#define TRACE_ARGS(...) __VA_OPT__(, ##__VA_ARGS__)
#define EMIT_TRACE(msg, ...)                                    \
  {                                                             \
    diagnostic d = {                                            \
      .severity = VM_DIAGNOSTIC_TRACE,                          \
      .error_code = PARSE_TRACE,                                \
      .phase = VM_PHASE_PARSER,                                 \
      .span = current().source_view,                            \
      .final_message = std::format(msg TRACE_ARGS(__VA_ARGS__)) \
    };                                                          \
    diagnostics->emit(d);                                       \
  }

  ocmd_ir oasm_parser::parse(diagnostic_engine* diag) {
    OTHER_ASSERT(diag != nullptr, "Diagnostic engine must not be null");
    PROFILE_SECTION("oasm_parser::parse");
    diagnostics = diag;

    oasm_error_sink error_sink{};
    const scoped_diagnostic_sink error_sink_scope(diagnostics, "oasm-error-sink", &error_sink);

    bool success = true;
    auto unknown_error = [this, &success](const std::string_view msg) {
      diagnostic d{
        .severity = VM_DIAGNOSTIC_ERROR,
        .error_code = VM_UNKNOWN_ERROR,
        .final_message = std::string(msg)
      };
      diagnostics->emit(d);
      synchronize();
      success = false;
    };

    if (tokens.empty()) {
      diagnostic d{
        .severity = VM_DIAGNOSTIC_ERROR,
        .error_code = PARSE_EMPTY_TOKEN_STREAM,
        .final_message = "No tokens to parse"
      };
      diagnostics->emit(d);
      return {};
    }

    if (tokens.size() < 2 || (tokens[0].type != TOKEN_TYPE_SOURCE_START && tokens.back().type != TOKEN_TYPE_EOF)) {
      diagnostic d{
        .severity = VM_DIAGNOSTIC_ERROR,
        .error_code = PARSE_INVALID_TOKEN_STREAM,
        .notes = {
          {
            .span = tokens[0].source_view,
            .message = std::format("First token must be SOURCE_START and last token must be EOF, first and last token are {} and {}", tokens[0].text, tokens.back().text),
          },
        }
      };
      diagnostics->emit(d);
      return {};
    }

    EMIT_TRACE("Parsing {} tokens", tokens.size());

    consume();  // consume SOURCE_START token
    section_ir sections;
    do {
      try {
        sections = parse_sections();
      } catch (const ocmd_toolchain_error& e) {
        diagnostic d{
          .severity = VM_DIAGNOSTIC_ERROR,
          .error_code = e.error,
          .phase = VM_PHASE_PARSER,
          .span = e.loc,
          .final_message = e.msg
        };
        diagnostics->emit(d);
        synchronize();
        success = false;
      } catch (const std::runtime_error& e) {
        unknown_error(std::format("Runtime error during parsing at token '{}': {}", current().text, e.what()));
      } catch (const std::exception& e) {
        unknown_error(std::format("Error during parsing at token '{}': {}", current().text, e.what()));
      } catch (...) {
        unknown_error(std::format("Unknown error during parsing at token '{}'", current().text));
      }
    } while (!finished());

    if (!success) {
      return {};
    }

    OTHER_ASSERT(cursor == tokens.size() - 1, "Expected to be at the last token after parsing, but cursor is at position {} out of {}", cursor, tokens.size());
    OTHER_ASSERT(tokens[cursor].type == TOKEN_TYPE_EOF, "Expected EOF token at end of parsing, but found type {} with text '{}'", static_cast<int>(tokens[cursor].type), tokens[cursor].text);

    try {
      process_code_sections(sections.sections);
      process_data_sections(sections.data_sections);
    } catch (const ocmd_toolchain_error& e) {
      diagnostic d{
        .severity = VM_DIAGNOSTIC_ERROR,
        .error_code = e.error,
        .span = e.loc,
        .final_message = e.msg
      };
      diagnostics->emit(d);
      return {};
    } catch (const std::exception& e) {
      unknown_error(std::format("Error during processing at token '{}': {}", current().text, e.what()));
      return {};
    } catch (...) {
      unknown_error(std::format("Unknown error during processing at token '{}'", current().text));
      return {};
    }

    if (!failure_processing) {
      ir_result.valid = true;
    }
    return ir_result;
  }

  void oasm_parser::synchronize() {
    constexpr size_t kNumAnchorTokens = 5;
    constexpr token_type kSynchronizingTokens[kNumAnchorTokens] = {
      TOKEN_TYPE_DOLLAR,
      TOKEN_TYPE_HASH,
      TOKEN_TYPE_SLASH,
      TOKEN_TYPE_PERCENT,
      TOKEN_TYPE_EOF,
    };
    while (!finished() && !std::ranges::any_of(std::span(kSynchronizingTokens, kNumAnchorTokens), [this](token_type type) { return check(type); })) {
      consume();
    }
  }

  section_ir oasm_parser::parse_sections() {
    PROFILE_SECTION("oasm_parser::parse_sections");
    section_ir sections;

    while (!finished()) {
      if (check(TOKEN_TYPE_DOLLAR)) {
        sections.sections.emplace_back(parse_code_block());
      } else if (check(TOKEN_TYPE_HASH)) {
        consume();
        parse_directive(sections);
      } else if (check(TOKEN_TYPE_SLASH)) {
        consume();
        parse_definition(sections);
      } else if (check(TOKEN_TYPE_PERCENT)) {
        ir_result.assets.push_back(parse_asset_block());
      } else {
        sections.sections.emplace_back(parse_code_block());
      }
    }

    return sections;
  }

  void oasm_parser::parse_directive(section_ir& sections) {
    if (!check(TOKEN_TYPE_IDENTIFIER) && !detail::is_keyword(current())) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected directive name after '#', found '{}'", current().type));
    }

    const auto dir = current();
    consume();
    EMIT_TRACE("Attempting to parse directive '#{}'", dir.text);

    if (finished()) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, "Expected '{' after directive name, but found end of file");
    }
    if (!check(TOKEN_TYPE_LEFT_BRACE)) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected '{{' after directive name, but found type {} with text '{}'", current().type, current().text));
    }
    consume();  // consume '{'

    if (detail::is_keyword(dir)) {
      parse_keyword_directive(sections, dir);
    } else {
      parse_identifier_directive(sections, dir);
    }

    if (finished()) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, "Expected '}' at end of directive block");
    }
    if (!check(TOKEN_TYPE_RIGHT_BRACE)) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, "Expected '}' at end of directive block");
    }
    consume();  // consume '}'
  }

  void oasm_parser::parse_keyword_directive(section_ir& sections, const token& directive_token) {
    switch (directive_token.type) {
      case TOKEN_TYPE_KW_DATA: sections.data_sections.emplace_back(parse_data_block(directive_token)); break;
      // case TOKEN_TYPE_KW_BIND: break;
      default:
        /// \todo: default to data here after checking if the token matches any builtin directives,
        ///        find out ways to define custom directives
        throw ocmd_toolchain_error(PARSE_UNKNOWN_DIRECTIVE, directive_token.source_view, std::format("Unknown directive '#{}'", directive_token.text));
    }
  }

  void oasm_parser::parse_identifier_directive(section_ir& sections, const token& identifier_token) {
    sections.data_sections.emplace_back(parse_data_block(identifier_token));
  }

  void oasm_parser::parse_definition(section_ir& sections) {
    if (finished()) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected definition/setting or comment after '/', found '{}'", current().text));
    }
    if (!check(TOKEN_TYPE_IDENTIFIER)) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected identifier for definition name after '/', but found type {} with text '{}'", current().type, current().text));
    }

    auto& def = ir_result.definitions.emplace_back(compiler_definition{
      .name = current().text,
    });
    consume();

    if (finished()) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected ':' after definition name, found '{}'", current().text));
    }
    if (!check(TOKEN_TYPE_COLON)) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected ':' after definition name, found '{}'", current().text));
    }
    consume();

    if (finished()) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected value for definition, found '{}'", current().text));
    }
    // clang-format off
    if (check(TOKEN_TYPE_KW_BEGIN) || check(TOKEN_TYPE_KW_END) || 
        check(TOKEN_TYPE_KW_DATA) || check(TOKEN_TYPE_KW_ADDRESS_TYPE) ||
        (current().type >= TOKEN_TYPE_KW_I8_TYPE && current().type <= TOKEN_TYPE_KW_USER_DEFINED_TYPE)) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Unexpected keyword '{}' in definition value", current().text));
    }
    // clang-format on

    def.value = current();
    consume();
  }

  code_section_ir oasm_parser::parse_code_block() {
    EMIT_TRACE("Attempting to parse code block");

    code_section_ir section;
    if (check(TOKEN_TYPE_DOLLAR)) {
      // must be $ <name> :
      consume();  // consume the '$'

      if (!check(TOKEN_TYPE_IDENTIFIER)) {
        throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected identifier after '$' for code block name, found '{}'", current().text));
      }
      section.name = current().text;
      consume();
      EMIT_TRACE(" - code block: {}", section.name);

      if (!check(TOKEN_TYPE_COLON)) {
        throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected ':' after code block name, found '{}'", current().text));
      }
      consume();
    } else {
      section.name = "__natural_entry";
      EMIT_TRACE(" - code block: {}", section.name);
    }

    uint32_t instruction_index = 0;
    /// labels still waiting for the instruction they name; several in a row name the same one
    size_t pending_labels = 0;
    const auto name_pending_labels = [&section, &pending_labels](const uint32_t index) {
      for (; pending_labels > 0; --pending_labels) {
        section.jump_labels[section.jump_labels.size() - pending_labels].instruction_index = index;
      }
    };

    /// now read everything until END keyword
    while (!finished() && !detail::end_of_code_section(current())) {
      if (detail::is_next_section_marker(current())) {
        break;
      }

      if (check(TOKEN_TYPE_AT)) {
        consume();  // consume '@'
        EMIT_TRACE(" - attempting to parse label: {}", current().text);

        if (finished() || !check(TOKEN_TYPE_IDENTIFIER)) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected identifier after '@' for label definition, found '{}'", current().text));
        }

        section.jump_labels.emplace_back(code_section_ir::jump_label_ir{ .name = current().text });
        ++pending_labels;
        consume();

        if (finished() || !check(TOKEN_TYPE_COLON)) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected ':' after label name, found '{}'", current().text));
        }
        consume();  // consume ':'
      } else if (detail::is_instruction_keyword(current())) {
        name_pending_labels(instruction_index);
        instruction_index = parse_instruction(section, instruction_index);
      } else {
        consume();
      }
    }
    /// a label after the last instruction names the ret that process_code_sections adds
    name_pending_labels(instruction_index);

    if (check(TOKEN_TYPE_KW_END)) {
      consume();
    }

    return section;
  }

  uint32_t oasm_parser::parse_instruction(code_section_ir& section, uint32_t curr_instruction_idx, bool set_instr_index) {
    OTHER_ASSERT(detail::is_instruction_keyword(current()), "Expected instruction keyword at the beginning of instruction parsing, but found type {} with text '{}'", current().type, current().text);

    uint32_t instruction_index = curr_instruction_idx;

    token curr_token = current();
    canonical_opcode category_and_type = get_canonical_opcode(curr_token);
    EMIT_TRACE(" - attempting to parse instruction: {} (canonical opcode: {})", curr_token.text, category_and_type);
    consume();

    auto& instr = section.instructions.emplace_back(code_section_ir::instruction_ir{
      .instruction_index = instruction_index++,
      .opcode = category_and_type,
    });
    instr.span = curr_token.source_view;
    if (set_instr_index) {
      section.jump_labels.back().instruction_index = instr.instruction_index;
      EMIT_TRACE(" - jump label '{}' instruction index {}", section.jump_labels.back().name, instr.instruction_index);
    }

    auto raw_param_tokens = look_from_now() |
      std::views::take_while([](const token& tok) { return !detail::is_eol_marker(tok); }) |
      std::ranges::to<ostd::vector<token>>();
    for (const auto& _ : raw_param_tokens) {
      consume();
    }

    auto param_tokens = detail::collect_instruction_parameter_tokens(raw_param_tokens);
    const size_t params_size = std::ranges::size(param_tokens);
    if (params_size > 3) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Too many parameters for instruction '{}', expected at most 3 but found {}", curr_token.text, params_size));
    }

    uint32_t instr_parity = canonical_instruction::opcode_parity(category_and_type);
    if (params_size > instr_parity) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected at most {} parameters for instruction '{}', but found {}", instr_parity, curr_token.text, params_size));
    }

    size_t arg_idx = 0;
    for (const auto& param_token : param_tokens) {
      instr.arguments[arg_idx++] = param_token;
    }

    return instruction_index;
  }

  data_section_ir oasm_parser::parse_data_block(const token& directive_token) {
    data_section_ir section;
    section.name = directive_token.text;
    EMIT_TRACE("Attempting to parse data block: {}", section.name);

    while (!finished()) {
      /// dot implies tag name begin
      if (check(TOKEN_TYPE_RIGHT_BRACE)) {
        break;
      }

      if (check(TOKEN_TYPE_DOLLAR)) {
        throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Forgot to end data block, expected '}}' before code block, found '{}'", current().text));
      }
      if (check(TOKEN_TYPE_HASH)) {
        throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Forgot to end data block, expected '}}' before directive block, found '{}'", current().text));
      }

      if (check(TOKEN_TYPE_DOT)) {
        EMIT_TRACE(" - attempting to parse field");

        consume();  // consume the '.'
        token name;
        token type_label;

        if (!check(TOKEN_TYPE_IDENTIFIER)) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected identifier for data object name found '{}'", current().text));
        }
        name = current();
        consume();
        EMIT_TRACE(" - data field: {}", name.text);

        if (finished()) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected ':' after data object name, found end of file"));
        }
        if (!check(TOKEN_TYPE_COLON)) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected ':' after data object name, found '{}'", current().text));
        }
        consume();

        if (finished()) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected type label or '=' after ':' in data object definition found end of file"));
        }
        if (detail::is_type_keyword(current())) {
          type_label = current();
          consume();
        }

        if (finished()) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected '=' after data object definition prefix"));
        }
        if (!check(TOKEN_TYPE_EQUAL)) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected '=' after data object type label found '{}'", current().text));
        }
        consume();

        /// first check all value types about to be conecatenated to decide type then
        //    collect all tokens until the next dot or closing brace
        auto value_tokens = look_from_now() |
          detail::get_data_object_value_filter() |
          std::ranges::to<ostd::vector<token>>();
        if (value_tokens.empty()) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected value for data object, but found none"));
        }
        if (value_tokens.back().type == TOKEN_TYPE_EOF) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected '}}' to close data block '#{}'", directive_token.text));
        }

        std::string full_value_text;
        for (const auto& _ : value_tokens) {
          full_value_text += _.text;
          consume();
        }
        EMIT_TRACE(" - data field value: {}", full_value_text);

        if (!check(TOKEN_TYPE_DOT) && !check(TOKEN_TYPE_RIGHT_BRACE)) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected end of data object value with '.' or '}}', but found type {} with text '{}'", current().type, current().text));
        }

        data_type final_deduced_type = data_type::OCMD_DATA_TYPE_INVALID;
        if (type_label.type != TOKEN_TYPE_INVALID) {
          final_deduced_type = data_object::data_type_from_label(type_label.text);
        } else {
          final_deduced_type = data_object::deduce_data_type_from_tokens(value_tokens);
        }

        if (type_label.type == TOKEN_TYPE_KW_ADDRESS_TYPE && final_deduced_type == OCMD_DATA_TYPE_BLOB) {
          final_deduced_type = OCMD_DATA_TYPE_ADDRESS;
        }
        EMIT_TRACE(" - final deduced type: {}", final_deduced_type);

        if (final_deduced_type == OCMD_DATA_TYPE_ADDRESS) {
          if (value_tokens.size() != 1) {
            throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected a single token for address type, but found {}", value_tokens.size()));
          }
          if (value_tokens[0].type != TOKEN_TYPE_HEX_LITERAL) {
            throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected a single hexadecimal literal for address type, but found {} tokens", value_tokens.size()));
          }
        }

        if (final_deduced_type == OCMD_DATA_TYPE_BLOB) {
          if (!std::ranges::all_of(value_tokens, [](const token& tok) { return tok.type == TOKEN_TYPE_HEX_LITERAL || tok.type == TOKEN_TYPE_INTEGER_LITERAL; })) {
            throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected all tokens for blob type to be hexadecimal or integer literals"));
          }
        }

        if (final_deduced_type == OCMD_DATA_TYPE_STRING) {
          if (value_tokens.size() > 1) {
            if (!std::ranges::all_of(value_tokens, [](const token& tok) { return tok.type == TOKEN_TYPE_STRING_LITERAL; })) {
              throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected all tokens to be string literals for string data type, but found a token of type {}", std::ranges::find_if(value_tokens, [](const token& tok) { return tok.type != TOKEN_TYPE_STRING_LITERAL; })->type));
            }
            value_tokens = value_tokens | detail::filter_empty_strings() | std::ranges::to<ostd::vector<token>>();
          } else {
            if (value_tokens[0].type != TOKEN_TYPE_STRING_LITERAL) {
              throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("Expected string literal for string data type, but found token of type {}", value_tokens[0].type));
            }
          }
        }

        EMIT_TRACE(" - field valid");
        token value_token{ TOKEN_TYPE_DATA_VALUE, full_value_text, current().source_view };
        section.objects.push_back(data_section_ir::data_object_ir{
          .name = name.text,
          .type_label = type_label.text,
          .value_token = value_token,
          .deduced_type = final_deduced_type,
        });
      } else {
        consume();
      }
    }

    if (finished()) {
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, "Expected '}' at end of data block, but found end of file");
    }

    return section;
  }

  token oasm_parser::expect(const token_type type, const std::string_view what) {
    if (!check(type)) {
      const bool line_end = check(TOKEN_TYPE_SEMICOLON) || finished();
      throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, current().source_view, std::format("expected {}, found {}", what, line_end ? "the end of the line" : std::format("'{}'", current().text)));
    }
    const token found = current();
    consume();
    return found;
  }

  asset_node oasm_parser::parse_asset_block() {
    const token mark = expect(TOKEN_TYPE_PERCENT, "'%'");
    asset_node asset;
    asset.name = expect(TOKEN_TYPE_IDENTIFIER, "the asset's name after '%'").text;
    expect(TOKEN_TYPE_COLON, "':' after the asset's name");
    asset.kind = expect(TOKEN_TYPE_IDENTIFIER, "the asset's kind after ':'").text;
    expect(TOKEN_TYPE_SEMICOLON, "the end of the line after the asset's kind");
    EMIT_TRACE("Attempting to parse asset block: {} : {}", asset.name, asset.kind);

    parse_asset_lines(asset, mark);
    if (std::ranges::any_of(ir_result.assets, [&asset](const asset_node& earlier) { return earlier.kind == asset.kind && earlier.name == asset.name; })) {
      throw ocmd_toolchain_error(PARSE_DUPLICATE_DATA_OBJ, mark.source_view, std::format("this file has two asset blocks '%{} : {}'", asset.name, asset.kind));
    }
    ir_result.asset_origins.push_back(mark.source_view.start);
    return asset;
  }

  void oasm_parser::parse_asset_lines(asset_node& node, const token& opened_by) {
    while (true) {
      if (finished()) {
        throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, opened_by.source_view, std::format("'{}{}{}' is missing its 'end'", node.kind, node.name.empty() ? "" : " ", node.name));
      }

      const token word = expect(TOKEN_TYPE_IDENTIFIER, "set, begin, end, ref, use or edge");
      if (word.text == "end") {
        expect(TOKEN_TYPE_SEMICOLON, "the end of the line after 'end'");
        return;
      }

      if (word.text == "set" || word.text == "ref" || word.text == "use") {
        asset_field field = { .name = expect(TOKEN_TYPE_IDENTIFIER, std::format("a field's name after '{}'", word.text)).text };
        expect(TOKEN_TYPE_COMMA, "',' after the field's name");
        const token value_token = current();
        field.value = parse_asset_value();
        field.how = word.text == "set" ? ASSET_FIELD_SET : word.text == "ref" ? ASSET_FIELD_REF :
                                                                                ASSET_FIELD_USE;
        /// a part is named by a word; another asset by a word, or by where its file is
        const bool named = field.value.kind == ASSET_VALUE_WORD || (field.how == ASSET_FIELD_USE && field.value.kind == ASSET_VALUE_TEXT);
        if (field.how != ASSET_FIELD_SET && !named) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, value_token.source_view, std::format("'{}' takes a name{}", word.text, field.how == ASSET_FIELD_USE ? ", or a path in quotes" : ""));
        }
        if (std::ranges::find(node.fields, field.name, &asset_field::name) != node.fields.end()) {
          throw ocmd_toolchain_error(PARSE_DUPLICATE_DATA_OBJ, word.source_view, std::format("'{}' is given twice", field.name));
        }
        node.fields.push_back(std::move(field));
      } else if (word.text == "begin") {
        asset_node part;
        part.kind = expect(TOKEN_TYPE_IDENTIFIER, "the kind of the part after 'begin'").text;
        if (check(TOKEN_TYPE_COMMA)) {
          consume();
          part.name = expect(TOKEN_TYPE_IDENTIFIER, "the part's name after ','").text;
        }
        expect(TOKEN_TYPE_SEMICOLON, "the end of the line after the part");
        parse_asset_lines(part, word);
        node.parts.push_back(std::move(part));
        continue;
      } else if (word.text == "edge") {
        asset_edge edge = { .from = expect(TOKEN_TYPE_IDENTIFIER, "the name an edge starts at").text };
        expect(TOKEN_TYPE_COMMA, "',' between an edge's two names");
        edge.to = expect(TOKEN_TYPE_IDENTIFIER, "the name an edge ends at").text;
        node.edges.push_back(std::move(edge));
      } else {
        throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, word.source_view, std::format("a line of an asset block begins with set, begin, end, ref, use or edge, and not '{}'", word.text));
      }
      expect(TOKEN_TYPE_SEMICOLON, "the end of the line");
    }
  }

  asset_value oasm_parser::parse_asset_value() {
    const token value = current();
    const char* const first = value.text.data();
    const char* const last = first + value.text.size();
    switch (value.type) {
      case TOKEN_TYPE_INTEGER_LITERAL: {
        consume();
        asset_value number = { .kind = ASSET_VALUE_INTEGER };
        const std::from_chars_result read = std::from_chars(first, last, number.integer);
        if (read.ec != std::errc{} || read.ptr != last) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, value.source_view, std::format("'{}' is not a whole number that fits in 64 bits", value.text));
        }
        return number;
      }

      case TOKEN_TYPE_FLOATING_POINT_LITERAL: {
        consume();
        asset_value number = { .kind = ASSET_VALUE_DECIMAL };
        const std::from_chars_result read = std::from_chars(first, last, number.decimal);
        if (read.ec != std::errc{} || read.ptr != last) {
          throw ocmd_toolchain_error(PARSE_EXPECTED_TOKEN, value.source_view, std::format("'{}' is not a number", value.text));
        }
        return number;
      }

      case TOKEN_TYPE_STRING_LITERAL:
        consume();
        return { .kind = ASSET_VALUE_TEXT, .text = value.text };

      case TOKEN_TYPE_IDENTIFIER:
        consume();
        if (value.text == "true" || value.text == "false") {
          return { .kind = ASSET_VALUE_BOOL, .integer = value.text == "true" ? 1 : 0 };
        }
        return { .kind = ASSET_VALUE_WORD, .text = value.text };

      case TOKEN_TYPE_LEFT_BRACKET: {
        consume();
        asset_value list = { .kind = ASSET_VALUE_LIST };
        while (!check(TOKEN_TYPE_RIGHT_BRACKET)) {
          list.items.push_back(parse_asset_value());
          if (!check(TOKEN_TYPE_RIGHT_BRACKET)) {
            expect(TOKEN_TYPE_COMMA, "',' or ']' in the list");
          }
        }
        consume();
        return list;
      }

      default: return { .kind = ASSET_VALUE_WORD, .text = expect(TOKEN_TYPE_IDENTIFIER, "a value").text };
    }
  }

  void oasm_parser::process_code_sections(ostd::vector<code_section_ir>& sections) {
    PROFILE_SECTION("oasm_parser::process_code_sections");
    EMIT_TRACE("Processing code sections");

    /// \todo type-checking
    for (auto& section : sections) {
      for (auto& instr : section.instructions) {
        for (auto& arg_token : instr.arguments) {
          if (arg_token.type == TOKEN_TYPE_INVALID) {
            break;
          }

          bool accessing = false;
          if (arg_token.text.starts_with("[")) {
            if (!arg_token.text.ends_with("]")) {
              diagnostic err = {
                .severity = diagnostic_severity::VM_DIAGNOSTIC_ERROR,
                .error_code = vm_error_code::PARSE_EXPECTED_TOKEN,
                .phase = vm_phase::VM_PHASE_PARSER,
                .span = arg_token.source_view,
                .notes = {
                  {
                    .span = arg_token.source_view,
                    .message = "Expected ']' at end of indirect memory reference",
                  },
                }
              };
              diagnostics->emit(err);
              failure_processing = true;
            } else {
              accessing = true;
              arg_token.text = arg_token.text.substr(1, arg_token.text.size() - 2);
            }
          }

          switch (arg_token.type) {
            case TOKEN_TYPE_HEX_LITERAL:
              arg_token.text = arg_token.text.substr(2);
              arg_token.indirect = !accessing;
              arg_token.type = TOKEN_TYPE_ADDRESS;
              [[fallthrough]];
            case TOKEN_TYPE_INTEGER_LITERAL:
            case TOKEN_TYPE_FLOATING_POINT_LITERAL:
            case TOKEN_TYPE_STRING_LITERAL:
              break;

            case TOKEN_TYPE_IDENTIFIER:
              arg_token.indirect = !accessing;
              arg_token.type = TOKEN_TYPE_LABEL;
              break;

            default:
              if (arg_token.type >= TOKEN_TYPE_KW_R0 && arg_token.type <= TOKEN_TYPE_KW_RFLAG) {
                // valid
              } else {
                diagnostic err = {
                  .severity = diagnostic_severity::VM_DIAGNOSTIC_ERROR,
                  .error_code = vm_error_code::PARSE_INVALID_TOKEN_STREAM,
                  .phase = vm_phase::VM_PHASE_PARSER,
                  .span = arg_token.source_view,
                  .notes = {
                    {
                      .span = arg_token.source_view,
                      .message = std::format("Unexpected token type [{}] for argument '{}'", arg_token.type, arg_token.text),
                    },
                  }
                };
                diagnostics->emit(err);
                failure_processing = true;
              }
              break;
          }
        }
      }
    }

    /// now go through and finalize instructions into code block for final IR
    for (auto& section : sections) {
      auto& code_blk = ir_result.code_blocks.emplace_back(code_block{});
      code_blk.name = section.name;
      if (code_blk.name.empty()) {
        code_blk.name = std::format("code_block_{}", ir_result.code_blocks.size() - 1);
      }

      const bool label_past_end = std::ranges::any_of(section.jump_labels, [&section](const auto& label) { return label.instruction_index >= section.instructions.size(); });
      if (section.instructions.empty() || section.instructions.back().opcode != canonical_opcode::RET_OP || label_past_end) {
        auto& ret_instr = section.instructions.emplace_back();
        ret_instr.instruction_index = static_cast<uint16_t>(section.instructions.size() - 1);
        ret_instr.opcode = canonical_opcode::RET_OP;
      }

      for (auto& instr_ir : section.instructions) {
        auto& instr = code_blk.instructions.emplace_back();
        instr.opcode = instr_ir.opcode;
        instr.origin = instr_ir.span.start;

        for (const auto& arg_tok : instr_ir.arguments) {
          if (arg_tok.type == TOKEN_TYPE_INVALID) {
            break;
          }

          instr.arguments.push_back(raw_instruction::argument::from_token(arg_tok));
        }
      }

      for (const auto& lbl_ir : section.jump_labels) {
        auto& lbl = code_blk.jump_labels.emplace_back();
        lbl.name = lbl_ir.name;
        lbl.instruction_index = static_cast<uint16_t>(lbl_ir.instruction_index);
        EMIT_TRACE("   - jump label {} @ instruction {}", lbl.name, lbl.instruction_index);
      }
    }
  }

  void oasm_parser::process_data_sections(ostd::vector<data_section_ir>& sections) {
    PROFILE_SECTION("oasm_parser::process_data_sections");
    EMIT_TRACE("Processing data sections");

    for (auto& data_section : sections) {
      auto itr = std::ranges::find(ir_result.data_blocks, data_section.name, &data_block::name);
      if (itr == ir_result.data_blocks.end()) {
        ir_result.data_blocks.emplace_back(data_block{});
        itr = std::prev(ir_result.data_blocks.end());
        itr->name = data_section.name;
      }
      auto& data_blk = *itr;

      for (auto& obj_ir : data_section.objects) {
        auto itr = std::ranges::find(data_blk.objects, obj_ir.name, &data_object::name);
        if (itr != data_blk.objects.end()) {
          throw ocmd_toolchain_error(PARSE_DUPLICATE_DATA_OBJ, current().source_view, std::format("Duplicate data object name '{}' in data block '{}'", obj_ir.name, data_blk.name));
        }

        auto& obj = data_blk.objects.emplace_back();
        obj.name = obj_ir.name;
        obj.value_token = obj_ir.value_token;

        if (!obj_ir.type_label.empty()) {
          obj.type = data_object::data_type_from_label(obj_ir.type_label);
        } else {
          obj.type = obj_ir.deduced_type;
        }
        obj.data = data_object::data_from_token_and_type(obj.value_token, obj.type);
      }
    }
  }

  const token& oasm_parser::peek(size_t offset) const {
    if (finished()) {
      static token eof_token{ TOKEN_TYPE_EOF, "", source_span{} };
      return eof_token;
    } else {
      return tokens[cursor + offset];
    }
  }

  const token& oasm_parser::current() const {
    return peek(0);
  }

  const std::span<const token> oasm_parser::look_from_now(size_t count) const {
    if (finished()) {
      return {};
    }

    if (count == 0) {
      return std::span(tokens).subspan(cursor);
    } else {
      size_t available = tokens.size() - cursor;
      size_t to_take = std::min(count, available);
      return std::span(tokens).subspan(cursor, to_take);
    }
  }

  bool oasm_parser::finished() const {
    return cursor >= tokens.size() || tokens[cursor].type == TOKEN_TYPE_EOF;
  }

  void oasm_parser::consume() {
    cursor++;
  }

  bool oasm_parser::check(token_type type) const {
    return current().type == type;
  }

  bool oasm_parser::check(std::span<const token_type> types) const {
    return std::ranges::any_of(types, [this](token_type type) { return check(type); });
  }

  bool oasm_parser::check_next(token_type type) const {
    return peek(1).type == type;
  }

  bool oasm_parser::check_next(std::span<const token_type> types) const {
    return std::ranges::any_of(types, [this](token_type type) { return check_next(type); });
  }

  canonical_opcode oasm_parser::get_canonical_opcode(const token& tok) const {
    if (tok.type < TOKEN_TYPE_KW_STOPDEV || tok.type > TOKEN_TYPE_KW_PEEK) {
      throw ocmd_toolchain_error(PARSE_UNKNOWN_OPCODE_KEYWORD, tok.source_view, std::format("Token '{}' is not a valid instruction keyword", tok.text));
    }

    switch (tok.type) {
      /// 0 table
      case TOKEN_TYPE_KW_STOPDEV: return canonical_opcode::STOPDEV_OP;
      case TOKEN_TYPE_KW_DUMP: return canonical_opcode::DUMP_OP;
      case TOKEN_TYPE_KW_VIEW_STATE: return canonical_opcode::VIEW_STATE_OP;
      case TOKEN_TYPE_KW_CLEAR: return canonical_opcode::CLEAR_OP;
      /// 1 table
      case TOKEN_TYPE_KW_WRITE: return canonical_opcode::WRITE_OP;
      case TOKEN_TYPE_KW_SET: return canonical_opcode::SET_OP;
      case TOKEN_TYPE_KW_CMP: return canonical_opcode::CMP_OP;
      case TOKEN_TYPE_KW_CMPGT: return canonical_opcode::CMPGT_OP;
      case TOKEN_TYPE_KW_CMPLT: return canonical_opcode::CMPLT_OP;
      case TOKEN_TYPE_KW_AND: return canonical_opcode::AND_OP;
      case TOKEN_TYPE_KW_OR: return canonical_opcode::OR_OP;
      case TOKEN_TYPE_KW_XOR: return canonical_opcode::XOR_OP;
      case TOKEN_TYPE_KW_LSHIFT: return canonical_opcode::LSHIFT_OP;
      case TOKEN_TYPE_KW_RSHIFT: return canonical_opcode::RSHIFT_OP;
      case TOKEN_TYPE_KW_MOV: return canonical_opcode::MOV_OP;
      /// 2 table
      case TOKEN_TYPE_KW_GOTO: return canonical_opcode::GOTO_OP;
      case TOKEN_TYPE_KW_JE: return canonical_opcode::JE_OP;
      case TOKEN_TYPE_KW_JNE: return canonical_opcode::JNE_OP;
      case TOKEN_TYPE_KW_CALL: return canonical_opcode::CALL_OP;
      case TOKEN_TYPE_KW_RET: return canonical_opcode::RET_OP;
      case TOKEN_TYPE_KW_SYSCALL: return canonical_opcode::SYSCALL_OP;
      /// 3 table
      case TOKEN_TYPE_KW_ADD: return canonical_opcode::ADD_OP;
      case TOKEN_TYPE_KW_SUB: return canonical_opcode::SUB_OP;
      case TOKEN_TYPE_KW_MUL: return canonical_opcode::MUL_OP;
      case TOKEN_TYPE_KW_DIV: return canonical_opcode::DIV_OP;
      case TOKEN_TYPE_KW_MOD: return canonical_opcode::MOD_OP;
      /// 5 table
      case TOKEN_TYPE_KW_FADD: return canonical_opcode::FADD_OP;
      case TOKEN_TYPE_KW_FSUB: return canonical_opcode::FSUB_OP;
      case TOKEN_TYPE_KW_FMUL: return canonical_opcode::FMUL_OP;
      case TOKEN_TYPE_KW_FDIV: return canonical_opcode::FDIV_OP;
      case TOKEN_TYPE_KW_FCMP: return canonical_opcode::FCMP_OP;
      case TOKEN_TYPE_KW_FCMPGT: return canonical_opcode::FCMPGT_OP;
      case TOKEN_TYPE_KW_FCMPLT: return canonical_opcode::FCMPLT_OP;
      case TOKEN_TYPE_KW_ITOF: return canonical_opcode::ITOF_OP;
      case TOKEN_TYPE_KW_FTOI: return canonical_opcode::FTOI_OP;
      case TOKEN_TYPE_KW_FROUND: return canonical_opcode::FROUND_OP;
      case TOKEN_TYPE_KW_SCMPGT: return canonical_opcode::SCMPGT_OP;
      case TOKEN_TYPE_KW_SCMPLT: return canonical_opcode::SCMPLT_OP;
      case TOKEN_TYPE_KW_SDIV: return canonical_opcode::SDIV_OP;
      case TOKEN_TYPE_KW_SMOD: return canonical_opcode::SMOD_OP;
      case TOKEN_TYPE_KW_PEEK: return canonical_opcode::PEEK_OP;
      default:
        throw ocmd_toolchain_error(PARSE_UNKNOWN_OPCODE_KEYWORD, tok.source_view, std::format("Unhandled instruction keyword type [{}] ({})", tok.type, tok.text));
    }
  }

#undef EMIT_TRACE
#undef TRACE_ARGS

}  // namespace other