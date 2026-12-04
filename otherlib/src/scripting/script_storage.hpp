/**
 * \file scripting/script_storage.hpp
 *
 * what a game keeps from one run to the next, as its script asks it: named stores of
 * named values, each store a TOML file, and whole files beside them. every script language
 * asks these and nothing of its own
 *
 * a project in work keeps them in its own `.other/saved`, a packaged game in the user's
 * application data under the project's name, and `storage.folder` in the config puts them
 * elsewhere
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_STORAGE_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_STORAGE_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {
  namespace script_storage {

    /// where a project's saved data goes: the config's folder if it names one, a project
    ///  in work's own `.other/saved`, and for a packaged game the user's application data
    filepath folder_for(const std::string_view configured, const filepath& project_file, const std::string_view project_name, bool packaged);

    /// the folder everything is read from and written to. with none, which is how it
    ///  stands with no project open, a store is kept only while the game runs and a save
    ///  says so. setting it forgets every store that was read
    void set_folder(const filepath& folder);
    const filepath& folder();

    /// a store's and a file's name: letters, digits, '-', '_' and '.', 64 at most, not
    ///  beginning with a dot. it is a file's name and never a path
    bool is_name(const std::string_view name);

    enum class kind : uint8_t {
      NONE,
      INTEGER,
      DECIMAL,
      BOOLEAN,
      TEXT,
      VEC2,
      VEC3,
      VEC4,
    };

    /// whether a store has a value by that name, and of what kind. a store with a name
    ///  that is none has nothing
    bool has(const std::string_view store, const std::string_view key);
    kind kind_of(const std::string_view store, const std::string_view key);
    ostd::vector<std::string> keys(const std::string_view store);

    /// each gives what it was told to when the store has no such value, or one of another
    ///  kind. a whole number is read as a float and a float with no fraction as a whole one
    int64_t get_integer(const std::string_view store, const std::string_view key, int64_t otherwise);
    double get_decimal(const std::string_view store, const std::string_view key, double otherwise);
    bool get_boolean(const std::string_view store, const std::string_view key, bool otherwise);
    std::string get_text(const std::string_view store, const std::string_view key, const std::string_view otherwise);
    /// parts is 2, 3 or 4: a vector of another length is not that vector
    glm::vec4 get_vector(const std::string_view store, const std::string_view key, const glm::vec4& otherwise, size_t parts);

    /// each is false for a store or a key with no name. the value is in the store at
    ///  once and in its file when the store is saved
    bool set_integer(const std::string_view store, const std::string_view key, int64_t value);
    bool set_decimal(const std::string_view store, const std::string_view key, double value);
    bool set_boolean(const std::string_view store, const std::string_view key, bool value);
    bool set_text(const std::string_view store, const std::string_view key, const std::string_view value);
    bool set_vector(const std::string_view store, const std::string_view key, const glm::vec4& value, size_t parts);

    /// false when there was no such value
    bool remove(const std::string_view store, const std::string_view key);
    bool clear(const std::string_view store);

    /// written to a new file that then takes the old one's place: a game that dies in
    ///  the middle leaves the old one whole. false, with why in the log, when it was not
    bool save(const std::string_view store);
    /// every store that was changed since it was read or saved
    bool save_all();
    /// a play or a game has ended: what was changed is saved, and every store is
    ///  forgotten, so that the next reads what is in the files
    void end_play();

    /// a whole file of a game's own making, by name, in the same folder. bytes go in a
    ///  text as they are. nothing for a file there is none of
    opt<std::string> read_file(const std::string_view name);
    bool write_file(const std::string_view name, const std::string_view contents);
    bool has_file(const std::string_view name);
    bool delete_file(const std::string_view name);

  }  // namespace script_storage
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_STORAGE_HPP
