/**
 * \file asset/asset_database.cpp
 **/
#include "asset/asset_database.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>

#include <toml++/toml.hpp>

#include <xxHash/xxh3.h>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

namespace other {
  namespace {

    constexpr std::string_view kMountSeparator = "://";

    std::string lowered(const std::string_view text) {
      std::string out{ text };
      std::ranges::transform(out, out.begin(), [](unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
      return out;
    }

    /// the id of an entry, from its path under its mount. the same number the asset
    ///  system gives a file it loads from there, but asked of any name a disk can hold
    natural_t id_of(const std::string_view mount_path) {
      return XXH3_64bits(mount_path.data(), mount_path.size());
    }

    /// what a TOML file says it is, with `asset-type`. most TOML files say nothing, being
    ///  no asset, and that is not worth a word in the log
    asset::type kind_a_toml_file_names(const filepath& file) {
      std::string named;
      try {
        named = toml::parse_file(file.string()).at_path("asset-type").value_or(std::string{});
      } catch (const std::exception&) {
        return asset::EMPTY;
      }
      switch (FNV(named)) {
        case FNV("rendering-pipeline"): return asset::RENDERING_PIPELINE;
        case FNV("scene"): return asset::SCENE;
        case FNV("material"): return asset::MATERIAL;
        default: return asset::EMPTY;
      }
    }

    /// what a file of the command language's declarations declares first, by a look at
    ///  its text: the first word outside every block that names a kind of asset. the
    ///  file is not built, which is slow and says what is wrong with it in the log
    asset::type kind_a_declaration_file_declares(const filepath& file) {
      constexpr size_t kMostRead = 256 * 1024;
      std::ifstream in(file, std::ios::binary);
      if (!in.is_open()) {
        return asset::EMPTY;
      }
      std::string text(kMostRead, '\0');
      in.read(text.data(), static_cast<std::streamsize>(text.size()));
      text.resize(static_cast<size_t>(in.gcount()));

      int32_t depth = 0;
      size_t at = 0;
      while (at < text.size()) {
        const size_t line_end = std::min(text.find('\n', at), text.size());
        std::string_view line{ text.data() + at, line_end - at };
        at = line_end + 1;
        if (const size_t comment = line.find('#'); comment != std::string_view::npos) {
          line = line.substr(0, comment);
        }
        const size_t first = line.find_first_not_of(" \t\r");
        if (first != std::string_view::npos && depth == 0) {
          const std::string_view rest = line.substr(first);
          const std::string_view word = rest.substr(0, rest.find_first_of(" \t{"));
          if (word == "material") {
            return asset::MATERIAL;
          }
          if (word == "pipeline") {
            return asset::RENDERING_PIPELINE;
          }
          if (word == "input-map") {
            return asset::INPUT_MAP;
          }
          if (word == "animation-graph") {
            return asset::ANIMATION_GRAPH;
          }
        }
        for (const char c : line) {
          depth += c == '{' ? 1 : c == '}' ? -1 :
                                             0;
        }
      }
      return asset::EMPTY;
    }

    /// the kinds whose files name other files
    bool names_files(const asset::type kind) {
      return kind == asset::SCENE || kind == asset::MATERIAL || kind == asset::PREFAB || kind == asset::ANIMATION_GRAPH;
    }

    /// what a file is, by its ending, and for a file of declarations by what it declares
    asset::type kind_of(const filepath& file) {
      const std::string ending = lowered(file.extension().generic_string());
      const asset::type by_ending = asset::get_type_from_extension(ending);
      if (by_ending != asset::ASSET_DECLARATION) {
        return by_ending;
      }
      return ending == ".toml" ? kind_a_toml_file_names(file) : kind_a_declaration_file_declares(file);
    }

    /// why a file or folder cannot be called that. none when it can
    opt<std::string> name_problem(const std::string_view name) {
      if (name.empty() || name == "." || name == "..") {
        return "It has to have a name.";
      }
      if (name.find_first_of("/\\:*?\"<>|") != std::string_view::npos) {
        return "A name cannot have any of / \\ : * ? \" < > | in it.";
      }
      if (std::ranges::any_of(name, [](const char c) -> bool { return static_cast<unsigned char>(c) < 0x20; })) {
        return "A name is one line of text.";
      }
      if (name.front() == ' ' || name.back() == ' ' || name.back() == '.') {
        return "A name does not begin with a space, or end with a space or a dot.";
      }
      return std::nullopt;
    }

    std::string joined(const std::string_view folder, const std::string_view name) {
      return folder.empty() ? std::string{ name } : std::format("{}/{}", folder, name);
    }

    void look_into(const filepath& root, const filepath& folder, ostd::vector<std::string>& paths, ostd::vector<bool>& folders, ostd::vector<uintmax_t>& sizes, ostd::vector<int64_t>& times) {
      std::error_code ec;
      ostd::vector<std::filesystem::directory_entry> inside;
      for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        inside.push_back(*it);
      }
      /// the output folders of a C# project are not the project's to browse
      const bool script_project = std::ranges::any_of(inside, [](const std::filesystem::directory_entry& entry) -> bool {
        std::error_code is_ec;
        return entry.is_regular_file(is_ec) && entry.path().extension() == ".csproj";
      });

      for (const std::filesystem::directory_entry& entry : inside) {
        std::string name;
        std::string path;
        try {
          name = entry.path().filename().generic_string();
          path = entry.path().lexically_relative(root).generic_string();
        } catch (const std::exception&) {
          /// a name this program cannot write: it cannot be named in a scene either
          continue;
        }
        if (name.empty() || name.front() == '.') {
          continue;
        }

        if (entry.is_directory(ec)) {
          if (script_project && (name == "bin" || name == "obj")) {
            continue;
          }
          paths.push_back(path);
          folders.push_back(true);
          sizes.push_back(0);
          times.push_back(0);
          look_into(root, entry.path(), paths, folders, sizes, times);
        } else if (entry.is_regular_file(ec)) {
          std::error_code size_ec;
          std::error_code time_ec;
          const uintmax_t size = entry.file_size(size_ec);
          const auto written = entry.last_write_time(time_ec);
          paths.push_back(path);
          folders.push_back(false);
          sizes.push_back(size_ec ? 0 : size);
          times.push_back(time_ec ? 0 : static_cast<int64_t>(written.time_since_epoch().count()));
        }
      }
    }

  }  // namespace

  std::string_view asset_entry::name() const {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string_view{ path } : std::string_view{ path }.substr(slash + 1);
  }

  std::string_view asset_entry::parent() const {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string_view{} : std::string_view{ path }.substr(0, slash);
  }

  asset_database::asset_database() = default;

  asset_database::~asset_database() {
    watch(0.0);
  }

  ostd::vector<asset_database::seen> asset_database::look(const filepath& folder) {
    ostd::vector<std::string> paths;
    ostd::vector<bool> folders;
    ostd::vector<uintmax_t> sizes;
    ostd::vector<int64_t> times;
    std::error_code ec;
    if (std::filesystem::is_directory(folder, ec)) {
      look_into(folder, folder, paths, folders, sizes, times);
    }

    ostd::vector<seen> found;
    found.reserve(paths.size());
    for (size_t i = 0; i < paths.size(); ++i) {
      found.push_back({ .path = std::move(paths[i]), .folder = folders[i], .size = sizes[i], .modified = times[i] });
    }
    std::ranges::sort(found, {}, &seen::path);
    return found;
  }

  void asset_database::set_roots(std::span<const asset_root> new_roots) {
    PROFILE_SECTION("asset_database::set_roots");
    root_list.assign(new_roots.begin(), new_roots.end());
    by_root.clear();
    by_root.resize(root_list.size());
    references.clear();
    changed.clear();
    ++changes;
    {
      const std::lock_guard lock(shared);
      watched_folders.clear();
      for (const asset_root& root : root_list) {
        watched_folders.push_back(root.folder);
      }
      ++generation;
      posted.clear();
    }
    woken.notify_all();
    refresh();
  }

  void asset_database::watch(double seconds) {
    {
      const std::lock_guard lock(shared);
      interval = seconds;
    }
    if (seconds <= 0.0) {
      if (watching.joinable()) {
        watching.request_stop();
        woken.notify_all();
        watching.join();
      }
      return;
    }
    if (!watching.joinable()) {
      watching = std::jthread{ [this](std::stop_token stop) { run(stop); } };
    }
  }

  void asset_database::run(std::stop_token stop) {
    /// what was last posted for each root, so that a look that finds the same is not
    ostd::vector<ostd::vector<seen>> last;
    uint64_t last_generation = 0;
    while (!stop.stop_requested()) {
      ostd::vector<filepath> folders;
      uint64_t looking_for = 0;
      double wait = 1.0;
      {
        const std::lock_guard lock(shared);
        folders = watched_folders;
        looking_for = generation;
        wait = interval;
      }
      if (looking_for != last_generation) {
        last.assign(folders.size(), {});
        last_generation = looking_for;
      }

      for (size_t root = 0; root < folders.size() && !stop.stop_requested(); ++root) {
        ostd::vector<seen> found = look(folders[root]);
        if (found == last[root]) {
          continue;
        }
        last[root] = found;
        const std::lock_guard lock(shared);
        posted.push_back({ .generation = looking_for, .root = root, .found = std::move(found) });
      }

      std::unique_lock lock(shared);
      woken.wait_for(lock, stop, std::chrono::duration<double>(wait > 0.0 ? wait : 1.0), [this, looking_for]() -> bool { return generation != looking_for; });
    }
  }

  void asset_database::refresh() {
    PROFILE_SECTION("asset_database::refresh");
    bool any = false;
    ostd::vector<asset_change> all;
    for (size_t root = 0; root < root_list.size(); ++root) {
      if (apply(root, look(root_list[root].folder))) {
        any = true;
        all.append_range(changed);
      }
    }
    if (any) {
      changed = std::move(all);
    }
  }

  bool asset_database::tick() {
    const bool any = take_looks();
    if (references_wanted && references_read_at != changes) {
      read_next_references();
    }
    return any;
  }

  bool asset_database::take_looks() {
    ostd::vector<posted_look> taken;
    uint64_t now = 0;
    {
      const std::lock_guard lock(shared);
      if (posted.empty()) {
        return false;
      }
      taken = std::move(posted);
      posted.clear();
      now = generation;
    }

    PROFILE_SECTION("asset_database::tick");
    bool any = false;
    ostd::vector<asset_change> all;
    for (const posted_look& look_result : taken) {
      /// a look at folders that are no longer the roots says nothing
      if (look_result.generation != now || look_result.root >= root_list.size()) {
        continue;
      }
      if (apply(look_result.root, look_result.found)) {
        any = true;
        all.append_range(changed);
      }
    }
    if (any) {
      changed = std::move(all);
    }
    return any;
  }

  asset_entry asset_database::made(size_t root, const seen& from) const {
    const asset_root& of = root_list[root];
    asset_entry entry = { .root = static_cast<uint32_t>(root), .folder = from.folder, .path = from.path, .size = from.size, .modified = from.modified };
    entry.id = id_of(std::format("{}/{}{}", of.name, of.prefix, from.path));
    entry.kind = from.folder ? asset::EMPTY : kind_of(of.folder / from.path);
    return entry;
  }

  bool asset_database::apply(size_t root, const ostd::vector<seen>& found) {
    PROFILE_SECTION("asset_database::apply");
    ostd::vector<asset_entry>& had = by_root[root];
    ostd::vector<asset_entry> now;
    now.reserve(found.size());
    ostd::vector<asset_change> differences;

    /// both are in the order of their paths: one pass over the two
    size_t old_at = 0;
    for (const seen& item : found) {
      while (old_at < had.size() && had[old_at].path < item.path) {
        differences.push_back({ .what = asset_change::kind::REMOVED, .entry = std::move(had[old_at]) });
        ++old_at;
      }
      if (old_at < had.size() && had[old_at].path == item.path && had[old_at].folder == item.folder) {
        asset_entry kept = std::move(had[old_at]);
        ++old_at;
        if (kept.size != item.size || kept.modified != item.modified) {
          /// a file of declarations may declare another kind of thing now
          kept = made(root, item);
          differences.push_back({ .what = asset_change::kind::CHANGED, .entry = kept });
        }
        now.push_back(std::move(kept));
        continue;
      }
      if (old_at < had.size() && had[old_at].path == item.path) {
        /// a file where a folder was, or the other way
        differences.push_back({ .what = asset_change::kind::REMOVED, .entry = std::move(had[old_at]) });
        ++old_at;
      }
      now.push_back(made(root, item));
      differences.push_back({ .what = asset_change::kind::ADDED, .entry = now.back() });
    }
    for (; old_at < had.size(); ++old_at) {
      differences.push_back({ .what = asset_change::kind::REMOVED, .entry = std::move(had[old_at]) });
    }

    had = std::move(now);
    if (differences.empty()) {
      return false;
    }
    changed = std::move(differences);
    ++changes;
    return true;
  }

  std::span<const asset_entry> asset_database::entries(uint32_t root) const {
    return root < by_root.size() ? std::span<const asset_entry>{ by_root[root] } : std::span<const asset_entry>{};
  }

  const asset_entry* asset_database::find(natural_t id) const {
    for (const ostd::vector<asset_entry>& of_root : by_root) {
      const auto found = std::ranges::find(of_root, id, &asset_entry::id);
      if (found != of_root.end()) {
        return &*found;
      }
    }
    return nullptr;
  }

  const asset_entry* asset_database::find(uint32_t root, const std::string_view path) const {
    if (root >= by_root.size()) {
      return nullptr;
    }
    const ostd::vector<asset_entry>& of_root = by_root[root];
    const auto found = std::ranges::lower_bound(of_root, path, {}, &asset_entry::path);
    return found != of_root.end() && found->path == path ? &*found : nullptr;
  }

  const asset_entry* asset_database::find_file(const filepath& file) const {
    std::error_code ec;
    const filepath whole = std::filesystem::weakly_canonical(std::filesystem::absolute(file, ec), ec);
    for (size_t root = 0; root < root_list.size(); ++root) {
      const filepath folder = std::filesystem::weakly_canonical(root_list[root].folder, ec);
      const filepath under = whole.lexically_relative(folder);
      if (under.empty() || *under.begin() == filepath{ ".." } || under == filepath{ "." }) {
        continue;
      }
      if (const asset_entry* found = find(static_cast<uint32_t>(root), under.generic_string()); found != nullptr) {
        return found;
      }
    }
    return nullptr;
  }

  const asset_entry* asset_database::find_written(const std::string_view written_path) const {
    const size_t separator = written_path.find(kMountSeparator);
    if (separator == std::string_view::npos) {
      return find_file(filepath{ written_path });
    }
    const std::string_view mount = written_path.substr(0, separator);
    const std::string_view rest = written_path.substr(separator + kMountSeparator.size());
    for (size_t root = 0; root < root_list.size(); ++root) {
      const asset_root& of = root_list[root];
      if (of.name == mount && rest.starts_with(of.prefix)) {
        if (const asset_entry* found = find(static_cast<uint32_t>(root), rest.substr(of.prefix.size())); found != nullptr) {
          return found;
        }
      }
    }
    return nullptr;
  }

  ostd::vector<const asset_entry*> asset_database::list(const asset_query& query) const {
    PROFILE_SECTION("asset_database::list");
    ostd::vector<const asset_entry*> listed;
    const std::string needle = lowered(query.text);
    const std::string below = query.under.empty() ? std::string{} : query.under + "/";

    for (size_t root = 0; root < by_root.size(); ++root) {
      if (query.root.has_value() && *query.root != root) {
        continue;
      }
      const ostd::vector<asset_entry>& of_root = by_root[root];
      /// everything below a folder is together, since a path begins with its folder's
      auto at = below.empty() ? of_root.begin() : std::ranges::lower_bound(of_root, below, {}, &asset_entry::path);
      for (; at != of_root.end() && at->path.starts_with(below); ++at) {
        const asset_entry& entry = *at;
        if (!query.recursive && entry.parent().size() != query.under.size()) {
          continue;
        }
        if (entry.folder) {
          if (!query.folders) {
            continue;
          }
        } else if (!query.files) {
          continue;
        } else if (entry.kind == asset::EMPTY) {
          if (!query.other_files) {
            continue;
          }
        } else if (query.kinds != 0 && (query.kinds & asset_query::kind_bit(entry.kind)) == 0) {
          continue;
        }
        if (!needle.empty() && lowered(entry.name()).find(needle) == std::string::npos) {
          continue;
        }
        listed.push_back(&entry);
      }
    }
    return listed;
  }

  filepath asset_database::file_of(const asset_entry& entry) const {
    return root_list[entry.root].folder / entry.path;
  }

  std::string asset_database::written(const asset_entry& entry) const {
    const asset_root& of = root_list[entry.root];
    return std::format("{}{}{}{}", of.name, kMountSeparator, of.prefix, entry.path);
  }

  std::string asset_database::mount_path(const asset_entry& entry) const {
    const asset_root& of = root_list[entry.root];
    return std::format("{}/{}{}", of.name, of.prefix, entry.path);
  }

  const ostd::vector<natural_t>& asset_database::references_of(const asset_entry& entry) {
    read_references_of& read = references[entry.id];
    if (read.modified != entry.modified || entry.modified == 0) {
      read.modified = entry.modified;
      read.ids.clear();
      if (read_references) {
        for (const std::string& named : read_references(file_of(entry), entry.kind)) {
          read.ids.push_back(id_of(named));
        }
      }
    }
    return read.ids;
  }

  void asset_database::read_next_references() {
    if (reference_pass != changes) {
      reference_pass = changes;
      reference_root = 0;
      reference_index = 0;
    }
    for (; reference_root < by_root.size(); ++reference_root, reference_index = 0) {
      const ostd::vector<asset_entry>& of_root = by_root[reference_root];
      for (; reference_index < of_root.size(); ++reference_index) {
        const asset_entry& candidate = of_root[reference_index];
        if (candidate.folder || !names_files(candidate.kind)) {
          continue;
        }
        const auto read = references.find(candidate.id);
        if (read != references.end() && read->second.modified == candidate.modified) {
          continue;
        }
        PROFILE_SECTION("asset_database::read_next_references");
        references_of(candidate);
        ++reference_index;
        return;
      }
    }
    references_read_at = changes;
  }

  opt<ostd::vector<const asset_entry*>> asset_database::referrers_when_read(const asset_entry& entry) {
    references_wanted = true;
    if (references_read_at != changes) {
      return std::nullopt;
    }
    return referrers_of(entry);
  }

  ostd::vector<const asset_entry*> asset_database::referrers_of(const asset_entry& entry) {
    PROFILE_SECTION("asset_database::referrers_of");
    /// from now on files are read ahead: whoever asked once asks again
    references_wanted = true;
    /// a folder is referred to by whatever refers to something in it
    ostd::vector<natural_t> targets = { entry.id };
    if (entry.folder) {
      targets.clear();
      for (const asset_entry* inside : list({ .root = entry.root, .under = entry.path, .recursive = true, .folders = false, .other_files = true })) {
        targets.push_back(inside->id);
      }
      /// in order, so that each name a file has is looked for and not each target
      std::ranges::sort(targets);
    }

    ostd::vector<const asset_entry*> referrers;
    for (const ostd::vector<asset_entry>& of_root : by_root) {
      for (const asset_entry& candidate : of_root) {
        if (candidate.folder || !names_files(candidate.kind) || candidate.id == entry.id) {
          continue;
        }
        const ostd::vector<natural_t>& named = references_of(candidate);
        if (std::ranges::any_of(named, [&targets](const natural_t name) -> bool { return std::ranges::binary_search(targets, name); })) {
          referrers.push_back(&candidate);
        }
      }
    }
    return referrers;
  }

  opt<std::string> asset_database::locked(uint32_t root) const {
    if (root >= root_list.size()) {
      return "There is no such root.";
    }
    if (!root_list[root].writable) {
      return std::format("'{}' is not to be changed from here.", root_list[root].name);
    }
    return std::nullopt;
  }

  std::string asset_database::make_folder(uint32_t root, const std::string_view parent, const std::string_view name) {
    if (const opt<std::string> why = locked(root); why.has_value()) {
      return *why;
    }
    if (const opt<std::string> why = name_problem(name); why.has_value()) {
      return *why;
    }
    if (!parent.empty()) {
      const asset_entry* into = find(root, parent);
      if (into == nullptr || !into->folder) {
        return std::format("There is no folder '{}'.", parent);
      }
    }
    const filepath folder = root_list[root].folder / joined(parent, name);
    std::error_code ec;
    if (std::filesystem::exists(folder, ec)) {
      return std::format("There is a '{}' there already.", name);
    }
    if (!std::filesystem::create_directory(folder, ec) || ec) {
      return std::format("The folder '{}' could not be made.", folder.generic_string());
    }
    refresh();
    return {};
  }

  std::string asset_database::rename(natural_t id, const std::string_view new_name) {
    const asset_entry* entry = find(id);
    if (entry == nullptr) {
      return "There is no such file.";
    }
    if (const opt<std::string> why = locked(entry->root); why.has_value()) {
      return *why;
    }
    if (const opt<std::string> why = name_problem(new_name); why.has_value()) {
      return *why;
    }
    if (new_name == entry->name()) {
      return {};
    }
    const filepath from = file_of(*entry);
    if (!entry->folder && lowered(filepath{ new_name }.extension().generic_string()) != lowered(from.extension().generic_string())) {
      return std::format("A file keeps its ending: '{}' stays a '{}' file.", entry->name(), from.extension().generic_string());
    }
    const filepath to = from.parent_path() / new_name;
    std::error_code ec;
    /// a name that differs only in its letters' case is the same file to this disk
    if (std::filesystem::exists(to, ec) && !std::filesystem::equivalent(from, to, ec)) {
      return std::format("There is a '{}' there already.", new_name);
    }
    std::filesystem::rename(from, to, ec);
    if (ec) {
      return std::format("'{}' could not be renamed: {}", entry->name(), ec.message());
    }
    refresh();
    return {};
  }

  std::string asset_database::move(natural_t id, const std::string_view folder) {
    const asset_entry* entry = find(id);
    if (entry == nullptr) {
      return "There is no such file.";
    }
    if (const opt<std::string> why = locked(entry->root); why.has_value()) {
      return *why;
    }
    if (!folder.empty()) {
      const asset_entry* into = find(entry->root, folder);
      if (into == nullptr || !into->folder) {
        return std::format("There is no folder '{}'.", folder);
      }
    }
    if (folder == entry->parent()) {
      return {};
    }
    if (entry->folder && (folder == entry->path || folder.starts_with(entry->path + "/"))) {
      return "A folder cannot be moved into itself.";
    }
    const filepath from = file_of(*entry);
    const filepath to = root_list[entry->root].folder / joined(folder, entry->name());
    std::error_code ec;
    if (std::filesystem::exists(to, ec)) {
      return std::format("There is a '{}' there already.", entry->name());
    }
    std::filesystem::rename(from, to, ec);
    if (ec) {
      return std::format("'{}' could not be moved: {}", entry->name(), ec.message());
    }
    refresh();
    return {};
  }

  std::string asset_database::remove(natural_t id) {
    const asset_entry* entry = find(id);
    if (entry == nullptr) {
      return "There is no such file.";
    }
    if (const opt<std::string> why = locked(entry->root); why.has_value()) {
      return *why;
    }
    if (!take_away) {
      return "There is nothing here to take a file away with.";
    }
    const std::string name{ entry->name() };
    if (!take_away(file_of(*entry))) {
      return std::format("'{}' could not be taken away.", name);
    }
    refresh();
    return {};
  }

}  // namespace other
