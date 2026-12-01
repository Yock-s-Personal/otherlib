/**
 * \file asset/asset_database.hpp
 * the files a project has, and the engine's own, by folder and by kind: one answer to "what
 * assets are there" for whoever lists, finds or picks one. it is filled from the disk and
 * kept by looking again on a thread of its own, so a frame in which nothing changed pays
 * nothing for it. a driver that wants one makes one: a game does not
 **/
#ifndef OTHER_SCENE_ASSET_ASSET_DATABASE_HPP
#define OTHER_SCENE_ASSET_ASSET_DATABASE_HPP

#include <condition_variable>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "asset/asset.hpp"

namespace other {

  /// a folder whose files the database has, and what they are named under
  struct asset_root {
    /// the mount its files are named under: "test-project", "engine"
    std::string name = "";
    /// what stands between the mount and a file's path under this root: "" or "resources/"
    std::string prefix = "";
    filepath folder = "";
    /// under a root that is not writable nothing is made, renamed, moved or deleted
    bool writable = true;
  };

  struct asset_entry {
    /// the same on every machine: made from the entry's path under its mount
    natural_t id = 0;
    uint32_t root = 0;
    bool folder = false;
    /// EMPTY for a folder, and for a file of no kind the engine knows
    asset::type kind = asset::EMPTY;
    /// under its root, with forward slashes: "assets/materials/gold.omat"
    std::string path = "";
    uintmax_t size = 0;
    /// when it was last written, as the file system counts it. only to tell a change by
    int64_t modified = 0;

    /// its last part: "gold.omat"
    std::string_view name() const;
    /// the folder it is in, under its root. empty at the top
    std::string_view parent() const;
  };

  /// which entries are asked for
  struct asset_query {
    /// one root, or every root
    opt<uint32_t> root = std::nullopt;
    /// a folder under the root. empty for the top
    std::string under = "";
    /// what is in that folder only, or everything below it
    bool recursive = false;
    /// part of a name, in any case. empty for any name
    std::string text = "";
    /// a bit for each asset::type that is wanted. 0 for every kind
    uint32_t kinds = 0;
    bool folders = true;
    /// off for the folders alone
    bool files = true;
    /// files of no kind the engine knows
    bool other_files = false;

    static constexpr uint32_t kind_bit(asset::type kind) { return 1u << static_cast<uint32_t>(kind); }
  };

  struct asset_change {
    enum class kind : uint8_t {
      ADDED,
      REMOVED,
      /// the file's contents: its size, or when it was written
      CHANGED,
    };
    kind what = kind::ADDED;
    asset_entry entry;
  };

  class asset_database {
   public:
    /// the entries a file names, as paths under their mounts ("mount/assets/x.png"): what
    ///  a scene's objects use, and what a material's textures are
    using reference_reader = std::function<ostd::vector<std::string>(const filepath& file, asset::type kind)>;

    asset_database();
    ~asset_database();

    asset_database(const asset_database&) = delete;
    asset_database& operator=(const asset_database&) = delete;

    /// the folders it has from now on, each looked at before this returns
    void set_roots(std::span<const asset_root> new_roots);
    std::span<const asset_root> roots() const { return root_list; }
    /// looks again every so many seconds, on a thread of its own. 0 stops it
    void watch(double seconds);
    /// looks at every root now, on the calling thread
    void refresh();
    /// takes what the watching found since it was last asked. true when anything changed
    bool tick();

    /// goes up whenever an entry is added, removed or changed
    uint64_t revision() const { return changes; }
    /// what the last tick or refresh that changed anything changed
    std::span<const asset_change> last_changes() const { return changed; }

    /// every entry of a root, folders and files, in the order of their paths
    std::span<const asset_entry> entries(uint32_t root) const;
    const asset_entry* find(natural_t id) const;
    const asset_entry* find(uint32_t root, const std::string_view path) const;
    /// by where it is on the disk, or as a scene writes it ("mount://assets/x.png")
    const asset_entry* find_file(const filepath& file) const;
    const asset_entry* find_written(const std::string_view written) const;
    /// in the order of their paths, a root after another. good until the next change
    ostd::vector<const asset_entry*> list(const asset_query& query) const;

    filepath file_of(const asset_entry& entry) const;
    /// as a scene writes it: "test-project://assets/materials/gold.omat"
    std::string written(const asset_entry& entry) const;
    /// under its mount: "test-project/assets/materials/gold.omat"
    std::string mount_path(const asset_entry& entry) const;

    /// how a file is asked what it refers to. unset, nothing refers to anything
    reference_reader read_references = nullptr;
    /// the scenes and materials that name the entry, or for a folder anything in it. a
    ///  file is read again only when it was written since it was last read
    ostd::vector<const asset_entry*> referrers_of(const asset_entry& entry);
    /// the same for whoever asks every frame: it reads nothing itself. none while files
    ///  are still to be read, which tick does one a call from the first time this is
    ///  asked, so that no frame waits for a project's every scene
    opt<ostd::vector<const asset_entry*>> referrers_when_read(const asset_entry& entry);

    /// each answers empty when it was done, and otherwise why it was not. the database has
    ///  what was done before the call returns
    std::string make_folder(uint32_t root, const std::string_view parent, const std::string_view name);
    /// a file keeps its ending: its kind is its ending
    std::string rename(natural_t id, const std::string_view new_name);
    /// into another folder of its own root
    std::string move(natural_t id, const std::string_view folder);
    std::string remove(natural_t id);
    /// how a file or folder is taken away: to the system's bin, where there is one. set
    ///  for a test, which has no use for the bin
    std::function<bool(const filepath&)> take_away = nullptr;

   private:
    /// a file or folder as the disk has it. plain containers: these cross threads
    struct seen {
      std::string path;
      bool folder = false;
      uintmax_t size = 0;
      int64_t modified = 0;

      bool operator==(const seen&) const = default;
    };
    struct posted_look {
      uint64_t generation = 0;
      size_t root = 0;
      std::vector<seen> found;
    };
    struct read_references_of {
      int64_t modified = 0;
      ostd::vector<natural_t> ids;
    };

    static std::vector<seen> look(const filepath& folder);
    void run(std::stop_token stop);
    bool apply(size_t root, const std::vector<seen>& found);
    asset_entry made(size_t root, const seen& from) const;
    const ostd::vector<natural_t>& references_of(const asset_entry& entry);
    bool take_looks();
    /// reads the next file that was written since it was read, one a call
    void read_next_references();
    /// why nothing can be changed at an entry's root. none when it can
    opt<std::string> locked(uint32_t root) const;

    ostd::vector<asset_root> root_list;
    ostd::vector<ostd::vector<asset_entry>> by_root;
    ostd::unordered_map<natural_t, read_references_of> references;
    /// whether anyone has asked what names a file: until then nothing is read ahead
    bool references_wanted = false;
    /// the revision every file's references were last read for, and the one being read
    uint64_t references_read_at = ~uint64_t{ 0 };
    uint64_t reference_pass = ~uint64_t{ 0 };
    size_t reference_root = 0;
    size_t reference_index = 0;
    ostd::vector<asset_change> changed;
    uint64_t changes = 0;

    /// what the watching thread reads and writes, under the mutex
    std::mutex shared;
    std::condition_variable_any woken;
    std::vector<filepath> watched_folders;
    uint64_t generation = 0;
    double interval = 0.0;
    std::vector<posted_look> posted;
    std::jthread watching;
  };

}  // namespace other

#endif  // OTHER_SCENE_ASSET_ASSET_DATABASE_HPP
