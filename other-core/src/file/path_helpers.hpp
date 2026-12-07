/**
 * \file file/path_helpers.hpp
 **/
#ifndef OTHER_CORE_FILE_PATH_HELPERS_HPP
#define OTHER_CORE_FILE_PATH_HELPERS_HPP

#include <string>

namespace other {
  namespace detail {

    inline std::string_view trim(std::string_view s) {
      while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
      while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
      return s;
    }

    inline ostd::vector<std::string_view> split(std::string_view s, char sep) {
      ostd::vector<std::string_view> out;
      size_t start = 0;
      while (start <= s.size()) {
        const size_t pos = s.find(sep, start);
        out.push_back(s.substr(start, pos == std::string_view::npos ? std::string_view::npos : pos - start));
        if (pos == std::string_view::npos) break;
        start = pos + 1;
      }
      return out;
    }

    constexpr char fold_case(char c) {
      return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }

    constexpr bool chars_equal(char a, char b) {
#if OTHER_ENVIRONMENT_WINDOWS
      return fold_case(a) == fold_case(b);
#else
      return a == b;
#endif
    }

    inline bool equals_case_insensitive(std::string_view a, std::string_view b) {
      return a.size() == b.size() &&
        std::ranges::equal(a, b, [](char x, char y) { return fold_case(x) == fold_case(y); });
    }

  }  // namespace detail

  struct asset_path {
    std::string raw;
    filepath resolved;
    /// why the path leads nowhere, to follow "Asset path '<raw>' " in a message. empty when
    ///  it was found, and for an empty path
    std::string problem;

    inline bool found() const { return !resolved.empty(); }
  };

  std::string to_mount_qualified(const filepath& abs);

  /// the id a saved document gives a file. the mount search names the project's mount or
  ///  the engine's before the working directory's: a game is not started where the editor
  ///  was, and a package has the project's files and the engine's each under a folder
  std::string to_saved_asset_path(const filepath& abs);
  /// a path written through the working directory, as a saved document names its file now.
  ///  as it is when it is written any other way, or leads to no file
  std::string rename_from_working_directory(const std::string_view written);

  /// where an asset path leads: through its mount when it names one, as it is when it is
  ///  absolute, and from the search roots otherwise. logs nothing: whoever asks often says
  ///  what the problem is itself, once
  asset_path find_asset_path(const std::string_view raw, const filepath& referencing_file = {});
  /// the same, with a path that leads nowhere logged as an error
  asset_path resolve_asset_path(const std::string_view raw, const filepath& referencing_file = {});
  /// where a path is written: through its mount when it names one, as it is when it is
  ///  absolute, and from the project's folder otherwise (the working folder where there
  ///  is no project). the file need not be there. logs nothing
  asset_path find_write_path(const std::string_view raw);

  std::string normalize_lexical(const filepath& p);

  opt<std::string> try_relative(const filepath& path, const filepath& base);

  filepath dir_of(const filepath& path);
  filepath resolve_relative(const filepath& base, std::string_view relative_path);

  std::string virtualize(const filepath& path);
  filepath absolute_of(std::string_view virtual_path);

  bool is_under_any_project_mount(const filepath& path);
  bool is_environment_owned(const filepath& path);
  bool is_packaged_layout(const filepath& path);

  filepath environment_root_for(const filepath& exe);
  filepath environment_root();
  bool is_installed_build();
  bool is_packaged_build();

}  // namespace other

#endif  // OTHER_CORE_FILE_PATH_HELPERS_HPP