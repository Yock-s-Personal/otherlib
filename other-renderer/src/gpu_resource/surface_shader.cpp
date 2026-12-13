/**
 * \file gpu_resource/surface_shader.cpp
 **/
#include "gpu_resource/surface_shader.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>

#include "core/fnv.hpp"
#include "core/profiler.hpp"

namespace other {

  namespace {

    bool in_a_name(char c) {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    }

    bool is_space(char c) {
      return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    /// the text with every comment made spaces and its line ends kept: a place in it is the
    ///  same place in the text
    std::string without_comments(const std::string_view text) {
      std::string bare{ text };
      size_t at = 0;
      while (at + 1 < bare.size()) {
        if (bare[at] == '/' && bare[at + 1] == '/') {
          while (at < bare.size() && bare[at] != '\n') {
            bare[at++] = ' ';
          }
          continue;
        }
        if (bare[at] == '/' && bare[at + 1] == '*') {
          bare[at] = ' ';
          bare[at + 1] = ' ';
          at += 2;
          while (at < bare.size() && !(bare[at] == '*' && at + 1 < bare.size() && bare[at + 1] == '/')) {
            if (bare[at] != '\n') {
              bare[at] = ' ';
            }
            ++at;
          }
          if (at + 1 < bare.size()) {
            bare[at] = ' ';
            bare[at + 1] = ' ';
            at += 2;
          }
          continue;
        }
        ++at;
      }
      return bare;
    }

    /// the word is at the place and is not a part of a longer name
    bool word_at(const std::string_view bare, size_t at, const std::string_view word) {
      if (bare.substr(at, word.size()) != word) {
        return false;
      }
      const bool starts = at == 0 || !in_a_name(bare[at - 1]);
      const bool ends = at + word.size() >= bare.size() || !in_a_name(bare[at + word.size()]);
      return starts && ends;
    }

    size_t past_space(const std::string_view bare, size_t at) {
      while (at < bare.size() && is_space(bare[at])) {
        ++at;
      }
      return at;
    }

    std::string_view trimmed(std::string_view words) {
      while (!words.empty() && is_space(words.front())) {
        words.remove_prefix(1);
      }
      while (!words.empty() && is_space(words.back())) {
        words.remove_suffix(1);
      }
      return words;
    }

    struct kind_word {
      std::string_view word;
      material_value::kind kind;
      size_t numbers;
    };
    constexpr std::array kKindWords{
      kind_word{ "float", material_value::kind::F32, 1 },
      kind_word{ "vec2", material_value::kind::VEC2, 2 },
      kind_word{ "vec3", material_value::kind::VEC3, 3 },
      kind_word{ "vec4", material_value::kind::VEC4, 4 },
      kind_word{ "int", material_value::kind::I32, 1 },
      kind_word{ "bool", material_value::kind::B32, 1 },
    };

    opt<float> number_of(std::string_view word) {
      word = trimmed(word);
      if (word == "true") {
        return 1.f;
      }
      if (word == "false") {
        return 0.f;
      }
      if (!word.empty() && (word.back() == 'f' || word.back() == 'F')) {
        word.remove_suffix(1);
      }
      if (!word.empty() && word.front() == '+') {
        word.remove_prefix(1);
      }
      float value = 0.f;
      const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
      if (error != std::errc{} || end != word.data() + word.size()) {
        return std::nullopt;
      }
      return value;
    }

    material_value value_of_kind(material_value::kind kind, const glm::vec4& numbers) {
      switch (kind) {
        case material_value::kind::F32: return material_value::from(numbers.x);
        case material_value::kind::VEC2: return material_value::from(glm::vec2(numbers));
        case material_value::kind::VEC3: return material_value::from(glm::vec3(numbers));
        case material_value::kind::VEC4: return material_value::from(numbers);
        case material_value::kind::I32: return material_value::from(static_cast<int32_t>(numbers.x));
        case material_value::kind::B32: return material_value::from(numbers.x != 0.f);
        default: return material_value::from(0.f);
      }
    }

    /// what a line gives its uniform to start with, where that is plain numbers: one for
    ///  each of its parts, or one for all of them
    opt<material_value> starting_value(const kind_word& kind, std::string_view given) {
      given = trimmed(given);
      if (const size_t opens = given.find('('); opens != std::string_view::npos) {
        if (trimmed(given.substr(0, opens)) != kind.word || given.back() != ')') {
          return std::nullopt;
        }
        given = given.substr(opens + 1, given.size() - opens - 2);
      }
      glm::vec4 numbers{ 0.f };
      size_t count = 0;
      while (!given.empty()) {
        const size_t comma = given.find(',');
        const opt<float> number = number_of(given.substr(0, comma));
        if (!number.has_value() || count == 4) {
          return std::nullopt;
        }
        numbers[static_cast<glm::length_t>(count++)] = *number;
        given = comma == std::string_view::npos ? std::string_view{} : given.substr(comma + 1);
      }
      if (count == 1) {
        numbers = glm::vec4(numbers.x);
      } else if (count != kind.numbers) {
        return std::nullopt;
      }
      return value_of_kind(kind.kind, numbers);
    }

    float first_number(const material_value& value) {
      if (value.value_kind == material_value::kind::I32 || value.value_kind == material_value::kind::B32) {
        int32_t whole = 0;
        std::memcpy(&whole, &value.data.x, sizeof(whole));
        return static_cast<float>(whole);
      }
      return value.data.x;
    }

    bool one_number(material_value::kind kind) {
      return kind == material_value::kind::F32 || kind == material_value::kind::I32 || kind == material_value::kind::B32;
    }

    struct source_place {
      uint32_t line = 1;
      uint32_t file = 0;
    };

    /// the line a place of a shader's source is and the file it is of, as the driver
    ///  counts them: the last `#line n k` before it says both
    source_place place_at(const std::string_view source, size_t place) {
      source_place found;
      size_t from = 0;
      const std::string_view before = source.substr(0, place);
      for (size_t at = before.rfind("#line "); at != std::string_view::npos; at = at == 0 ? std::string_view::npos : before.rfind("#line ", at - 1)) {
        if (at != 0 && before[at - 1] != '\n') {
          continue;
        }
        const size_t end = before.find('\n', at);
        if (end == std::string_view::npos) {
          continue;
        }
        const std::string_view numbers = trimmed(before.substr(at + 6, end - at - 6));
        const char* const last = numbers.data() + numbers.size();
        const char* rest = std::from_chars(numbers.data(), last, found.line).ptr;
        while (rest < last && *rest == ' ') {
          ++rest;
        }
        std::from_chars(rest, last, found.file);
        from = end + 1;
        break;
      }
      found.line += static_cast<uint32_t>(std::ranges::count(before.substr(from), '\n'));
      return found;
    }

  }  // namespace

  const surface_param* surface_shader::find(natural_t name_hash) const {
    const auto found = std::ranges::find(params, name_hash, &surface_param::name_hash);
    return found == params.end() ? nullptr : &*found;
  }

  std::string surface_shader::stage_text(bool vertex_stage, bool with_light) const {
    std::string stage = text;
    const auto without = [&](size_t begin, size_t end) -> void {
      for (size_t at = begin; at < end && at < stage.size(); ++at) {
        if (stage[at] != '\n') {
          stage[at] = ' ';
        }
      }
    };
    if (vertex_stage) {
      without(surface_begin, surface_end);
    } else {
      without(vertex_begin, vertex_end);
    }
    if (vertex_stage || !with_light) {
      without(light_begin, light_end);
    }
    return stage;
  }

  surface_parse_result read_surface_text(const std::string_view text, const std::string_view name) {
    PROFILE_SECTION("read_surface_text");
    surface_parse_result result;
    surface_shader made{ .name = std::string{ name }, .text = std::string{ text } };
    const std::string bare = without_comments(text);

    ostd::vector<surface_param> pictures;
    int32_t depth = 0;
    for (size_t at = 0; at < bare.size(); ++at) {
      const char c = bare[at];
      if (c == '{') {
        ++depth;
        continue;
      }
      if (c == '}') {
        if (--depth < 0) {
          result.error = std::format("surface shader '{}': a '}}' closes nothing", name);
          return result;
        }
        continue;
      }
      if (depth != 0 || !(c == 'v' || c == 'u')) {
        continue;
      }

      const bool gives_nothing = word_at(bare, at, "void");
      if (gives_nothing || word_at(bare, at, "vec3")) {
        const size_t named = past_space(bare, at + 4);
        /// the three functions a file may have, by what each gives back
        std::string_view said;
        for (const std::string_view one : { std::string_view{ "vertex" }, std::string_view{ "surface" }, std::string_view{ "light" } }) {
          if ((one == "light") != gives_nothing && word_at(bare, named, one)) {
            said = one;
          }
        }
        if (said.empty()) {
          continue;
        }
        const size_t opens = past_space(bare, named + said.size());
        if (opens >= bare.size() || bare[opens] != '(') {
          continue;
        }
        /// one only said to be there, and written further down, is not the function
        const size_t body = bare.find_first_of("{;", opens);
        if (body == std::string::npos || bare[body] == ';') {
          continue;
        }
        int32_t inside = 0;
        size_t end = body;
        for (; end < bare.size(); ++end) {
          if (bare[end] == '{') {
            ++inside;
          } else if (bare[end] == '}' && --inside == 0) {
            break;
          }
        }
        if (end >= bare.size()) {
          result.error = std::format("surface shader '{}': the function '{}' is not closed", name, said);
          return result;
        }
        size_t& begin_of = said == "vertex" ? made.vertex_begin : said == "surface" ? made.surface_begin :
                                                                                      made.light_begin;
        size_t& end_of = said == "vertex" ? made.vertex_end : said == "surface" ? made.surface_end :
                                                                                  made.light_end;
        if (end_of > begin_of) {
          result.error = std::format("surface shader '{}': the function '{}' is written twice", name, said);
          return result;
        }
        begin_of = at;
        end_of = end + 1;
        at = end;
        continue;
      }

      if (!word_at(bare, at, "uniform")) {
        continue;
      }
      const size_t end = bare.find(';', at);
      if (end == std::string::npos) {
        result.error = std::format("surface shader '{}': a 'uniform' line has no ';'", name);
        return result;
      }
      const std::string_view line = trimmed(std::string_view{ bare }.substr(at + 7, end - at - 7));
      at = end;

      const size_t kind_end = std::min(line.find_first_of(" \t\r\n"), line.size());
      const std::string_view kind_said = line.substr(0, kind_end);
      const size_t given_at = line.find('=');
      const std::string_view uniform_name = trimmed(line.substr(kind_end, given_at == std::string_view::npos ? std::string_view::npos : given_at - kind_end));
      if (uniform_name.empty() || !std::ranges::all_of(uniform_name, in_a_name)) {
        result.warnings.push_back(std::format("surface shader '{}': '{}' is not one name (a list of them cannot be given by a material); it keeps what its line gives it", name, uniform_name));
        continue;
      }
      if (uniform_name.starts_with("OE_") || uniform_name.starts_with("oe_")) {
        result.warnings.push_back(std::format("surface shader '{}': '{}' has a name of the engine's; a material cannot give it", name, uniform_name));
        continue;
      }

      surface_param param{ .name = std::string{ uniform_name }, .name_hash = FNV(uniform_name) };
      if (made.find(param.name_hash) != nullptr || std::ranges::contains(pictures, param.name_hash, &surface_param::name_hash)) {
        result.error = std::format("surface shader '{}': '{}' is declared twice", name, uniform_name);
        return result;
      }
      if (kind_said == "sampler2D") {
        if (pictures.size() == kMostSurfacePictures) {
          result.warnings.push_back(std::format("surface shader '{}': '{}' is past the {} pictures a surface may have; it reads the first of them", name, uniform_name, kMostSurfacePictures));
          continue;
        }
        param.picture = true;
        param.color = !uniform_name.ends_with("_data");
        pictures.push_back(std::move(param));
        continue;
      }
      const auto kind = std::ranges::find(kKindWords, kind_said, &kind_word::word);
      if (kind == kKindWords.end()) {
        result.warnings.push_back(std::format("surface shader '{}': '{}' is a '{}', which a material cannot give; it keeps what its line gives it", name, uniform_name, kind_said));
        continue;
      }
      param.starting = value_of_kind(kind->kind, glm::vec4(0.f));
      if (given_at != std::string_view::npos) {
        if (const opt<material_value> given = starting_value(*kind, line.substr(given_at + 1)); given.has_value()) {
          param.starting = *given;
        } else {
          result.warnings.push_back(std::format("surface shader '{}': what '{}' starts as is not plain numbers; it starts as 0", name, uniform_name));
        }
      }
      made.params.push_back(std::move(param));
    }
    if (depth != 0) {
      result.error = std::format("surface shader '{}': a '{{' is not closed", name);
      return result;
    }
    if (!made.moves_vertices() && !made.fills_surface() && !made.lights()) {
      result.error = std::format(
        "surface shader '{}': it has none of 'void vertex(inout oe_vertex v)', 'void surface(in oe_point at, inout oe_surface s)' and 'vec3 light(in oe_point at, in oe_surface s, in oe_light l)'", name);
      return result;
    }
    made.sets_mirror = bare.contains(".mirror");
    made.reads_behind = bare.contains(".bend") || bare.contains(".through") || bare.contains(".depth_behind");

    made.params.insert(made.params.end(), std::make_move_iterator(pictures.begin()), std::make_move_iterator(pictures.end()));
    result.made = std::move(made);
    return result;
  }

  surface_parse_result read_surface_file(const filepath& path) {
    PROFILE_SECTION("read_surface_file");
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
      surface_parse_result result;
      result.error = std::format("surface shader '{}' could not be opened", path.string());
      return result;
    }
    std::stringstream text;
    text << file.rdbuf();
    return read_surface_text(text.str(), path.filename().string());
  }

  material_value surface_value_of(const surface_param& param, const material* mat) {
    if (mat == nullptr) {
      return param.starting;
    }
    const auto given = mat->params.find(param.name_hash);
    if (given == mat->params.end()) {
      return param.starting;
    }
    const material_value::kind wanted = param.starting.value_kind;
    if (given->second.value_kind == wanted) {
      return given->second;
    }
    /// a file's 1 is a whole number and its 1.0 is not: either is the one number asked for
    if (one_number(wanted) && one_number(given->second.value_kind)) {
      return value_of_kind(wanted, glm::vec4(first_number(given->second)));
    }
    return param.starting;
  }

  opt<std::string> with_surface_text(const std::string_view source, const surface_shader& surface, bool vertex_stage, bool with_light) {
    PROFILE_SECTION("with_surface_text");
    const size_t at = source.find(kSurfaceTextLine);
    if (at == std::string_view::npos) {
      return std::nullopt;
    }
    const size_t line_end = std::min(source.find('\n', at), source.size());
    std::string made;
    made.reserve(source.size() + surface.text.size() + 96);
    made.append(source.substr(0, at));
    made.append(vertex_stage ? "#define OE_IN_VERTEX 1" : "#define OE_IN_SURFACE 1");
    made.append(std::format("\n#line 1 {}\n", kSurfaceSourceNumber));
    made.append(surface.stage_text(vertex_stage, with_light));
    /// and the lines after it are the module's own again
    const source_place here = place_at(source, at);
    made.append(std::format("\n#line {} {}", here.line + 1, here.file));
    made.append(source.substr(line_end));
    return made;
  }

}  // namespace other
