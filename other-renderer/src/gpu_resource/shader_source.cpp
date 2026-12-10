/**
 * \file gpu_resource/shader_source.cpp
 **/
#include "gpu_resource/shader_source.hpp"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>

#include "core/profiler.hpp"

namespace other {

  namespace {

    /// a file that includes itself, through others or not, is stopped here
    constexpr size_t kDeepestInclude = 32;

    bool is_blank(char c) {
      return c == ' ' || c == '\t';
    }

    bool is_digit(char c) {
      return c >= '0' && c <= '9';
    }

    opt<std::string> text_of(const filepath& file) {
      std::ifstream stream(file);
      if (!stream.is_open()) {
        return std::nullopt;
      }
      std::stringstream read;
      read << stream.rdbuf();
      return read.str();
    }

    /// the path an include line names: the '#' is the first thing on its line
    opt<std::string_view> included_by(const std::string_view line) {
      size_t at = 0;
      while (at < line.size() && is_blank(line[at])) {
        ++at;
      }
      if (at >= line.size() || line[at] != '#') {
        return std::nullopt;
      }
      ++at;
      while (at < line.size() && is_blank(line[at])) {
        ++at;
      }
      constexpr std::string_view kWord = "include";
      if (!line.substr(at).starts_with(kWord)) {
        return std::nullopt;
      }
      at += kWord.size();
      if (at >= line.size() || !(is_blank(line[at]) || line[at] == '"')) {
        return std::nullopt;
      }
      const size_t opened = line.find('"', at);
      const size_t closed = opened == std::string_view::npos ? opened : line.find('"', opened + 1);
      if (closed == std::string_view::npos) {
        return std::nullopt;
      }
      return line.substr(opened + 1, closed - opened - 1);
    }

    size_t number_of(const filepath& file, ostd::vector<filepath>& files) {
      const auto found = std::ranges::find(files, file);
      if (found != files.end()) {
        return static_cast<size_t>(found - files.begin());
      }
      files.push_back(file);
      return files.size() - 1;
    }

    filepath whole_path(const filepath& file) {
      std::error_code ec;
      const filepath whole = std::filesystem::weakly_canonical(file, ec);
      return ec ? file : whole;
    }

    bool put_in(const std::string_view text, size_t number, const filepath& root, ostd::vector<filepath>& files, size_t depth, std::string& into, std::string& error) {
      into.append(std::format("#line 1 {}\n", number));
      uint32_t line_number = 0;
      size_t at = 0;
      while (at < text.size()) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string_view line = text.substr(at, end - at);
        at = end + 1;
        ++line_number;
        const opt<std::string_view> named = included_by(line);
        if (!named.has_value()) {
          into.append(line);
          into.push_back('\n');
          continue;
        }
        const filepath included = whole_path(root / filepath{ *named });
        if (depth >= kDeepestInclude) {
          error = std::format("{}({}): the file '{}' is included from itself", shown_shader_file(files[number]), line_number, *named);
          return false;
        }
        const opt<std::string> inner = text_of(included);
        if (!inner.has_value()) {
          error = std::format("{}({}): the included file '{}' is not there (looked for {})", shown_shader_file(files[number]), line_number, *named, included.generic_string());
          return false;
        }
        if (!put_in(*inner, number_of(included, files), root, files, depth + 1, into, error)) {
          return false;
        }
        /// and the lines after it are this file's own again
        into.append(std::format("#line {} {}\n", line_number + 1, number));
      }
      return true;
    }

  }  // namespace

  shader_text expand_shader_file(const filepath& file, const std::string_view head, ostd::vector<filepath>& files) {
    PROFILE_SECTION("expand_shader_file");
    const opt<std::string> text = text_of(file);
    if (!text.has_value()) {
      return { .error = std::format("the shader file '{}' is not there, or is not read", file.generic_string()) };
    }
    const filepath whole = whole_path(file);
    shader_text made;
    made.text.reserve(head.size() + text->size() * 4);
    made.text.append(head);
    if (!put_in(*text, number_of(whole, files), whole.parent_path(), files, 0, made.text, made.error)) {
      made.text.clear();
    }
    return made;
  }

  std::string name_shader_log(const std::string_view log, const std::function<opt<std::string>(uint32_t)>& file_of) {
    std::string named;
    named.reserve(log.size() + 128);
    size_t at = 0;
    while (at < log.size()) {
      const size_t end = std::min(log.find('\n', at), log.size());
      const std::string_view line = log.substr(at, end - at);
      const bool last = end >= log.size();
      at = end + 1;

      /// `0(41) : error` is one driver's way and `ERROR: 0:41:` or `0:41(12): error` the others'
      size_t from = 0;
      while (from < line.size() && is_blank(line[from])) {
        ++from;
      }
      for (const std::string_view word : { std::string_view{ "ERROR: " }, std::string_view{ "WARNING: " } }) {
        if (line.substr(from).starts_with(word)) {
          from += word.size();
        }
      }
      size_t digits = from;
      while (digits < line.size() && is_digit(line[digits])) {
        ++digits;
      }
      const bool bracketed = digits < line.size() && line[digits] == '(';
      const bool coloned = digits < line.size() && line[digits] == ':';
      size_t line_digits = digits + 1;
      while (line_digits < line.size() && is_digit(line[line_digits])) {
        ++line_digits;
      }
      const bool closed = !bracketed || (line_digits < line.size() && line[line_digits] == ')');
      opt<std::string> file;
      if (digits > from && (bracketed || coloned) && line_digits > digits + 1 && closed) {
        uint32_t number = 0;
        std::from_chars(line.data() + from, line.data() + digits, number);
        file = file_of(number);
      }
      if (file.has_value()) {
        named.append(line.substr(0, from));
        named.append(*file);
        named.push_back('(');
        named.append(line.substr(digits + 1, line_digits - digits - 1));
        named.push_back(')');
        named.append(line.substr(bracketed ? line_digits + 1 : line_digits));
      } else {
        named.append(line);
      }
      if (!last) {
        named.push_back('\n');
      }
    }
    return named;
  }

  std::string shown_shader_file(const filepath& file) {
    std::error_code ec;
    const filepath here = std::filesystem::current_path(ec);
    if (ec) {
      return file.generic_string();
    }
    const std::string from_here = file.lexically_proximate(here).generic_string();
    return from_here.starts_with("..") ? file.generic_string() : from_here;
  }

}  // namespace other
