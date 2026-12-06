/**
 * \file services/outside_asset_creators.cpp
 **/
#include "services/outside_asset_creators.hpp"

#include <algorithm>

#include "core/logger.hpp"

namespace other {

  namespace {

    /// ids and revisions are both taken from here, so neither is ever one that was used
    constinit uint64_t last_stamp = 0;

  }  // namespace

  natural_t outside_asset_creators::add(outside_asset_creator creator) {
    if (creator.menu.empty() || creator.menu.back() == '/' || !creator.make) {
      CORE_LOG_ERROR("Something that can be made in a folder needs a name and what makes it.");
      return 0;
    }

    const natural_t id = ++last_stamp;
    entries.push_back({ .id = id, .creator = std::move(creator) });
    changes = id;
    return id;
  }

  void outside_asset_creators::remove(natural_t id) {
    const auto found = std::ranges::find(entries, id, &entry::id);
    if (found == entries.end()) {
      return;
    }
    entries.erase(found);
    changes = ++last_stamp;
  }

  std::string outside_asset_creators::make(natural_t id, const std::string& file) {
    const auto found = std::ranges::find(entries, id, &entry::id);
    if (found == entries.end()) {
      return "What makes it is no longer there.";
    }
    /// a copy: what it runs may take the creator out
    const std::function<std::string(const std::string&)> make = found->creator.make;
    return make(file);
  }

}  // namespace other
