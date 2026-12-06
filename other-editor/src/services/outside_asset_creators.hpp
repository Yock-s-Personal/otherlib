/**
 * \file services/outside_asset_creators.hpp
 * what code that is not C# can make in a folder of the project. the list a menu shows is
 * C#'s (Other.Editor.AssetCreators), which reads these again when the revision changes;
 * this is the way into it for a project's Lua
 **/
#ifndef OTHER_EDITOR_SERVICES_OUTSIDE_ASSET_CREATORS_HPP
#define OTHER_EDITOR_SERVICES_OUTSIDE_ASSET_CREATORS_HPP

#include <functional>
#include <string>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

namespace other {

  struct outside_asset_creator {
    /// what its item is called: "Data/Loot Table". a '/' puts it in a menu under that one
    std::string menu;
    /// what the name of the file ends in: ".toml". empty for what is not one file of a kind
    std::string ending;
    /// the lower is the higher in the menu
    int32_t order = 0;
    /// given the whole file to write. answers with nothing when it was written, and
    ///  otherwise with why it was not
    std::function<std::string(const std::string&)> make;
  };

  class outside_asset_creators {
   public:
    struct entry {
      natural_t id = 0;
      outside_asset_creator creator;
    };

    /// what comes back takes it out again, and is 0 when it has no name or nothing to make
    natural_t add(outside_asset_creator creator);
    void remove(natural_t id);

    size_t count() const { return entries.size(); }
    /// null past the last
    const entry* at(size_t index) const { return index < entries.size() ? &entries[index] : nullptr; }
    /// another number after each add and remove, and never one that another of these had:
    ///  the C# list outlives the editor's services in the tests
    uint64_t revision() const { return changes; }

    /// why it was not made. empty when it was
    std::string make(natural_t id, const std::string& file);

   private:
    ostd::vector<entry> entries;
    uint64_t changes = 0;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_OUTSIDE_ASSET_CREATORS_HPP
