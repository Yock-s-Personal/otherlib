/**
 * \file file/path_helpers.cpp
 **/
#include "file/path_helpers.hpp"

#include "core/defines.hpp"
#include "file/filesystem.hpp"

namespace other {
  namespace {

    static filepath environment_install_prefix() {
      /// not the ${other-directory} tag: that follows environment_root() and is the repo in dev builds
      return get_other_environment_install_folder();
    }

    static filepath environment_build_root(const filepath& exe_dir) {
      /// dev builds run under <repo>/build/...; walk up from the exe looking for 'build'.
      ///  installed builds have no such ancestor (empty -> install prefix classifies instead)
      filepath dir = exe_dir;
      while (!dir.empty() && dir != dir.parent_path()) {
        if (dir.filename() == "build") {
          return dir;
        }
        dir = dir.parent_path();
      }
      return {};
    }

    static filepath environment_installed_root(const filepath& exe_dir) {
      /// an installed SDK keeps its programs in <root>/bin/<family> and its cmake package in
      ///  <root>/cmake: found by that, it works from wherever it was unpacked or installed
      if (exe_dir.parent_path().filename() != "bin") {
        return {};
      }
      const filepath root = exe_dir.parent_path().parent_path();
      std::error_code ec;
      if (root.empty() || !std::filesystem::is_regular_file(root / "cmake" / "otherlib-config.cmake", ec)) {
        return {};
      }
      return root;
    }

    static opt<filepath> resolve_mount_qualified(const std::string_view expanded) {
      const size_t sep = expanded.find(file_system::kPathSeparator);
      if (sep == std::string_view::npos) {
        return std::nullopt;
      }

      auto* fs = subsystem<file_system>::get();
      OTHER_ASSERT(fs != nullptr, "file_system unavailable");

      const std::string_view mount_name = expanded.substr(0, sep);
      const filepath rel{ std::string{ expanded.substr(sep + file_system::kPathSeparator.size()) } };

      ref<directory> mount = fs->get_mount(mount_name);
      if (mount != nullptr) {
        return (mount->absolute_path() / rel).lexically_normal();
      }

      /// mounts come up with the asset system; earlier callers (renderer backend defaults)
      ///  still need engine paths, and the engine mount is always environment_root()
      if (mount_name == file_system::kEngineMount) {
        return (environment_root() / rel).lexically_normal();
      }
      return std::nullopt;
    }

    static ostd::vector<filepath> search_roots(const filepath& referencing_file) {
      auto* fs = subsystem<file_system>::get();
      OTHER_ASSERT(fs != nullptr, "file_system unavailable");

      ostd::vector<filepath> roots = {};
      if (!referencing_file.empty()) {
        roots.push_back(dir_of(std::filesystem::absolute(referencing_file)));
      }

      /// \todo needs a small accessor on file_system: roots of every mount_scope::PROJECT mount
      for (const filepath& root : fs->project_mount_roots()) {
        roots.push_back(root);
      }
      roots.push_back(file_system::get_cwd());
      /// a path written from the folder beside a project, which a project's working folder was
      for (const filepath& root : fs->project_mount_roots()) {
        roots.push_back(root.parent_path());
      }

      if (ref<directory> engine = fs->get_mount(file_system::kEngineMount); engine != nullptr) {
        roots.push_back(engine->absolute_path());
      }
      return roots;
    }

  }  // namespace

  std::string to_mount_qualified(const filepath& abs) {
    /// virtualize yields "mount/rel/path.ext"; swap the first '/' for "://"
    std::string vp = virtualize(abs);
    const size_t slash = vp.find('/');
    OTHER_ASSERT(slash != std::string::npos, "virtualize produced a path with no mount segment: '{}'", vp);
    vp.replace(slash, 1, file_system::kPathSeparator);
    return vp;
  }

  std::string to_saved_asset_path(const filepath& abs) {
    std::string qualified = to_mount_qualified(abs);
    if (!qualified.starts_with(std::format("{}{}", file_system::kCwd, file_system::kPathSeparator))) {
      return qualified;
    }

    /// which of two mounts on the same folder a search finds is not defined, so the engine's
    ///  is asked for by name
    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "file_system subsystem unavailable in to_saved_asset_path");
    const ref<directory> engine = fs->get_mount(file_system::kEngineMount);
    if (engine == nullptr) {
      return qualified;
    }
    const opt<std::string> from_engine = try_relative(abs, engine->absolute_path());
    if (!from_engine.has_value()) {
      return qualified;
    }
    return std::format("{}{}{}", file_system::kEngineMount, file_system::kPathSeparator, *from_engine);
  }

  asset_path resolve_asset_path(const std::string_view raw, const filepath& referencing_file) {
    asset_path result = find_asset_path(raw, referencing_file);
    if (!result.problem.empty()) {
      CORE_LOG_ERROR("Asset path '{}' {}", raw, result.problem);
    }
    return result;
  }

  asset_path find_asset_path(const std::string_view raw, const filepath& referencing_file) {
    PROFILE_SECTION("find_asset_path");
    asset_path result = { .raw = std::string{ raw } };
    if (raw.empty()) {
      return result;
    }

    std::string expanded = perform_tag_replacement(raw);
    std::ranges::replace(expanded, '\\', '/');

    if (opt<filepath> mounted = resolve_mount_qualified(expanded); mounted.has_value()) {
      if (std::filesystem::exists(*mounted)) {
        result.resolved = *mounted;
      } else {
        result.problem = std::format("does not exist under its mount ({})", mounted->string());
      }
      return result;
    }

    /// a mount-qualified path whose mount is missing is an error, not a relative path
    if (const size_t sep = expanded.find(file_system::kPathSeparator); sep != std::string::npos) {
      result.problem = std::format("names mount '{}', which is not mounted", expanded.substr(0, sep));
      return result;
    }

    const filepath candidate{ expanded };
    if (candidate.is_absolute()) {
      if (std::filesystem::exists(candidate)) {
        result.resolved = candidate.lexically_normal();
      } else {
        result.problem = std::format("does not exist ({})", candidate.string());
      }
      return result;
    }

    const ostd::vector<filepath> roots = search_roots(referencing_file);
    for (const filepath& root : roots) {
      const filepath attempt = (root / candidate).lexically_normal();
      if (std::filesystem::exists(attempt)) {
        result.resolved = attempt;
        return result;
      }
    }

    result.problem = std::format("not found; searched {} roots (first: {})", roots.size(), roots.empty() ? "<none>" : roots.front().string());
    return result;
  }

  asset_path find_write_path(const std::string_view raw) {
    asset_path result = { .raw = std::string{ raw } };
    if (raw.empty()) {
      result.problem = "is empty";
      return result;
    }

    std::string expanded = perform_tag_replacement(raw);
    std::ranges::replace(expanded, '\\', '/');

    if (opt<filepath> mounted = resolve_mount_qualified(expanded); mounted.has_value()) {
      result.resolved = *mounted;
      return result;
    }
    if (const size_t sep = expanded.find(file_system::kPathSeparator); sep != std::string::npos) {
      result.problem = std::format("names mount '{}', which is not mounted", expanded.substr(0, sep));
      return result;
    }

    const filepath candidate{ expanded };
    if (candidate.is_absolute()) {
      result.resolved = candidate.lexically_normal();
      return result;
    }

    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "file_system unavailable");
    const ostd::vector<filepath> roots = fs->project_mount_roots();
    result.resolved = ((roots.empty() ? file_system::get_cwd() : roots.front()) / candidate).lexically_normal();
    return result;
  }

  std::string normalize_lexical(const filepath& p) {
    std::string s = p.lexically_normal().generic_string();
    if (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
  }

  opt<std::string> try_relative(const filepath& abs, const filepath& root_abs) {
    const std::string a = normalize_lexical(abs);
    const std::string r = normalize_lexical(root_abs);
    if (a.size() <= r.size() + 1) {
      return std::nullopt;
    }

    const std::string_view prefix{ a.data(), r.size() };
#if OTHER_ENVIRONMENT_WINDOWS
    if (!detail::equals_case_insensitive(prefix, r)) {
      return std::nullopt;
    }
#else
    if (prefix != r) {
      return std::nullopt;
    }
#endif

    if (a[r.size()] != '/') {
      return std::nullopt;
    }
    return a.substr(r.size() + 1);
  }

  filepath dir_of(const filepath& file) {
    const filepath parent = file.parent_path();
    OTHER_ASSERT(!parent.empty(), "'{}' has no parent directory", file.string());
    return parent;
  }

  filepath resolve_relative(const filepath& base_file, std::string_view rel) {
    std::string fixed{ rel };
    std::ranges::replace(fixed, '\\', '/');
    const filepath p{ fixed };
    return (p.is_absolute() ? p : dir_of(base_file) / p).lexically_normal();
  }

  std::string virtualize(const filepath& abs) {
    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "file_system subsystem unavailable in virtualize");

    const resolved_path rp = fs->deep_search_for_mount(abs);
    OTHER_ASSERT(rp.is_valid(), "'{}' is not under any mount - cannot be a dependency", abs.string());

    std::string vp{ rp.mount_name };
    for (const std::string& piece : rp.relative_path_components) {
      vp += '/';
      vp += piece;
    }
    vp += '/';
    vp += rp.file_name;
    vp += rp.extension;

    OTHER_ASSERT(!vp.empty() && vp.front() != '/' && vp.find('\\') == std::string::npos &&
                   vp.find("..") == std::string::npos,
                 "virtualize produced non-canonical '{}'", vp);
    return vp;
  }

  filepath absolute_of(std::string_view virtual_path) {
    const size_t slash = virtual_path.find('/');
    OTHER_ASSERT(slash != std::string_view::npos,
                 "canonical virtual paths start with a mount segment: '{}'", virtual_path);

    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "file_system subsystem unavailable in absolute_of");

    ref<directory> mount = fs->get_mount(virtual_path.substr(0, slash));
    OTHER_ASSERT(mount != nullptr, "unknown mount in virtual path '{}'", virtual_path);
    return mount->absolute_path() / filepath{ std::string{ virtual_path.substr(slash + 1) } };
  }

  bool is_under_any_project_mount(const filepath& abs) {
    auto* fs = subsystem<file_system>::get();
    OTHER_ASSERT(fs != nullptr, "file_system subsystem unavailable in is_under_any_project_mount");
    const resolved_path rp = fs->deep_search_for_mount(abs);
    return rp.is_valid() && rp.scope == mount_scope::PROJECT;
  }

  bool is_environment_owned(const filepath& abs) {
    static const std::array<filepath, 2> roots = is_packaged_build() || is_installed_build() ?
      std::array<filepath, 2>{ environment_root(), filepath{} } :
      std::array<filepath, 2>{ environment_build_root(get_current_exe_directory()), environment_install_prefix() };
    return std::ranges::any_of(roots, [&](const filepath& r) -> bool { return !r.empty() && try_relative(abs, r).has_value(); });
  }

  bool is_packaged_layout(const filepath& path) {
    if (path.empty()) {
      return false;
    }
    std::error_code ec;
    return std::filesystem::is_directory(path / "engine" / "resources", ec);
  }

  filepath environment_root_for(const filepath& exe) {
    /// packaged first: a package may sit under a folder named 'build'
    if (is_packaged_layout(exe)) {
      return exe / "engine";
    }

    /// before the build folder's rule: an SDK may be unpacked under a folder named 'build'
    if (const filepath installed = environment_installed_root(exe); !installed.empty()) {
      return installed;
    }

    const filepath build_root = environment_build_root(exe);
    if (!build_root.empty()) {
      return build_root.parent_path();
    }
    return environment_install_prefix();
  }

  filepath environment_root() {
    static const filepath root = environment_root_for(get_current_exe_directory());
    return root;
  }

  bool is_installed_build() {
    if (is_packaged_build()) {
      return false;
    }
    const filepath exe = get_current_exe_directory();
    return !environment_installed_root(exe).empty() || environment_build_root(exe).empty();
  }

  bool is_packaged_build() {
    return is_packaged_layout(get_current_exe_directory());
  }

}  // namespace other