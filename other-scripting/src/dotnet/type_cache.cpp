/**
 * \file dotnet/type_cache.cpp
 **/
#include "dotnet/type_cache.hpp"

#include <algorithm>

#include "core/fnv.hpp"
#include "core/profiler.hpp"

#include "dotnet/dotnet_assembly.hpp"
#include "dotnet/dotnet_host.hpp"

namespace other {
  namespace {

    constexpr script_type_kind kKinds[] = {
      { .name = "behavior", .base_type = "Other.Core.OtherBehavior" },
    };

    bool is_driver_module(const dotnet_type& type) {
      return type.owner != nullptr && type.owner->driver_module;
    }

    std::string_view assembly_name_of(const dotnet_type& type) {
      return type.owner != nullptr ? std::string_view{ type.owner->get_name() } : std::string_view{ "no loaded assembly" };
    }

    type_candidate candidate_of(const dotnet_type& type) {
      return { .assembly = assembly_name_of(type), .driver_module = is_driver_module(type), .id = type.dotnet_id };
    }

    /// whether candidate is the one the rule means, of two types with one name
    bool is_chosen_over(const type_candidate& candidate, const type_candidate& other) {
      if (candidate.driver_module != other.driver_module) {
        return !candidate.driver_module;
      }
      if (candidate.assembly != other.assembly) {
        return candidate.assembly < other.assembly;
      }
      return candidate.id < other.id;
    }

  }  // namespace

  std::span<const script_type_kind> script_type_kinds() {
    return kKinds;
  }

  type_choice choose_type(std::span<const type_candidate> candidates, const std::string_view answer) {
    OTHER_ASSERT(!candidates.empty(), "choose_type was given no candidates");
    type_choice choice;
    for (size_t i = 0; i < candidates.size(); ++i) {
      if (!answer.empty() && candidates[i].assembly == answer) {
        /// two of one assembly cannot be: the first is it
        return { .chosen = i, .by_answer = true };
      }
      if (is_chosen_over(candidates[i], candidates[choice.chosen])) {
        choice.chosen = i;
      }
    }
    return choice;
  }

  dotnet_type* type_cache::cache_type(dotnet_host* host, int32_t dotnet_id) {
    auto [itr, success] = cached_types.insert({ dotnet_id, dotnet_type(host, dotnet_id) });
    if (!success) {
      CORE_LOG_ERROR("Failed to cache .NET type [{}]", dotnet_id);
    }

    itr->second.initialize_type_interface();
    /// what the name was found as before may not be the one meant now
    name_cache.erase(FNV(itr->second.full_name()));
    ++changes;
    return &itr->second;
  }

  void type_cache::remove_type(int32_t dotnet_handle) {
    auto itr = cached_types.find(dotnet_handle);
    if (itr == cached_types.end()) {
      CORE_LOG_ERROR("Failed to remove .NET type [{}] from cache: not found", dotnet_handle);
      return;
    }

    name_cache.erase(FNV(itr->second.full_name()));
    id_cache.erase(dotnet_handle);
    cached_types.erase(itr);
    /// what was listed points at types and assemblies that may be gone
    shared.clear();
    shared_at = 0;
    ++changes;
  }

  void type_cache::clear_cache(dotnet_host* host) {
    cached_types.clear();
    name_cache.clear();
    id_cache.clear();
    shared.clear();
    shared_at = 0;
    ++changes;
  }

  dotnet_type* type_cache::get_type(const std::string_view name) {
    PROFILE_SECTION("type_cache::get_type");
    const uint64_t key = FNV(name);
    if (const auto known = name_cache.find(key); known != name_cache.end()) {
      return known->second;
    }

    ostd::vector<dotnet_type*> named = {};
    ostd::vector<type_candidate> candidates = {};
    for (auto& [id, type] : cached_types) {
      if (type.full_name() != name) {
        continue;
      }
      named.push_back(&type);
      candidates.push_back(candidate_of(type));
    }
    if (named.empty()) {
      return nullptr;
    }

    const std::string answer = choice_of(name);
    const type_choice choice = choose_type(candidates, answer);
    dotnet_type* chosen = named[choice.chosen];
    name_cache[key] = chosen;

    /// said when the name is first found, which is once until an assembly comes or goes.
    ///  a name that was answered for is not a fault and nothing is said
    if (named.size() > 1 && !choice.by_answer) {
      std::string others = "";
      bool same_kind = false;
      for (const dotnet_type* type : named) {
        if (type == chosen) {
          continue;
        }
        others += std::format("{}'{}'", others.empty() ? "" : ", ", assembly_name_of(*type));
        same_kind |= is_driver_module(*type) == is_driver_module(*chosen);
      }
      if (!answer.empty()) {
        CORE_LOG_WARN("The type '{}' was said to be the one in '{}', which has no type of that name now. The one in '{}' is used, not the one in {}.", name, answer, assembly_name_of(*chosen), others);
      } else if (same_kind) {
        CORE_LOG_ERROR("More than one loaded script assembly has a type named '{}'. The one in '{}' is used, not the one in {}: rename one of them, or put it in a namespace.", name, assembly_name_of(*chosen), others);
      } else {
        CORE_LOG_WARN("The type '{}' is in '{}' and also in {}, which the driver loaded for its own use. The one in '{}' is used.", name, assembly_name_of(*chosen), others, assembly_name_of(*chosen));
      }
    }
    return chosen;
  }

  dotnet_type* type_cache::get_type(int32_t id) {
    bool contains = id_cache.contains(id);
    dotnet_type* res = nullptr;
    if (!contains) {
      auto itr = cached_types.find(id);
      if (itr != cached_types.end()) {
        res = &itr->second;
        id_cache[id] = res;
      }
    } else {
      res = id_cache[id];
    }
    return res;
  }

  void type_cache::set_choice(const std::string_view name, const std::string_view assembly) {
    const std::string key{ name };
    const auto had = answers.find(key);
    if (assembly.empty()) {
      if (had == answers.end()) {
        return;
      }
      answers.erase(had);
    } else if (had != answers.end() && had->second == assembly) {
      return;
    } else {
      answers[key] = std::string{ assembly };
    }
    name_cache.erase(FNV(name));
    ++changes;
  }

  std::string type_cache::choice_of(const std::string_view name) const {
    const auto found = answers.find(std::string{ name });
    return found != answers.end() ? found->second : std::string{};
  }

  const ostd::vector<shared_type_name>& type_cache::shared_names(dotnet_host* host) {
    PROFILE_SECTION("type_cache::shared_names");
    OTHER_ASSERT(host != nullptr, "shared_names was given no host");
    if (shared_at != changes) {
      shared.clear();
      shared_at = changes;

      /// every type of an assembly under its name, and each kind's base type as it is come by
      ostd::map<std::string, ostd::vector<const dotnet_type*>> by_name;
      int32_t bases[std::size(kKinds)];
      std::ranges::fill(bases, -1);
      bool base_found[std::size(kKinds)] = {};
      for (const auto& [id, type] : cached_types) {
        if (type.owner == nullptr) {
          continue;
        }
        std::string name = type.full_name();
        for (size_t k = 0; k < std::size(kKinds); ++k) {
          if (!base_found[k] && name == kKinds[k].base_type) {
            bases[k] = id;
            base_found[k] = true;
          }
        }
        by_name[std::move(name)].push_back(&type);
      }

      for (const auto& [name, types] : by_name) {
        if (types.size() < 2) {
          continue;
        }
        const script_type_kind* kind = nullptr;
        for (size_t k = 0; k < std::size(kKinds) && kind == nullptr; ++k) {
          if (!base_found[k]) {
            continue;
          }
          const bool of_kind = std::ranges::any_of(types, [&](const dotnet_type* type) -> bool {
            return type->dotnet_id != bases[k] && host->interop().derived_from(type->dotnet_id, bases[k]);
          });
          kind = of_kind ? &kKinds[k] : nullptr;
        }
        if (kind == nullptr) {
          continue;
        }

        shared_type_name entry = { .name = name, .kind = std::string{ kind->name } };
        for (const dotnet_type* type : types) {
          entry.assemblies.push_back(type->owner);
        }
        const std::string answer = choice_of(name);
        if (std::ranges::contains(entry.assemblies, answer, &assembly::get_name)) {
          entry.answer = answer;
        }
        shared.push_back(std::move(entry));
      }
    }

    /// a driver marks its modules after they are loaded, so the order is made as it is asked for
    for (shared_type_name& entry : shared) {
      std::ranges::sort(entry.assemblies, [](const assembly* a, const assembly* b) -> bool {
        return is_chosen_over({ .assembly = a->get_name(), .driver_module = a->driver_module }, { .assembly = b->get_name(), .driver_module = b->driver_module });
      });
    }
    return shared;
  }

}  // namespace other
