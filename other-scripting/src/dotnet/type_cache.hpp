/**
 * \file dotnet/type_cache.hpp
 **/
#ifndef OTHER_SCRIPTING_DOTNET_TYPE_CACHE_HPP
#define OTHER_SCRIPTING_DOTNET_TYPE_CACHE_HPP

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/memory_pool.hpp"
#include "core/ref.hpp"

#include "dotnet/dotnet_type.hpp"

namespace other {

  class dotnet_host;

  /// a kind of type that a file names, as a scene names a behaviour. a name is asked about
  ///  when a type of a listed kind has it in more than one loaded assembly: a later kind of
  ///  script asset is one more row of script_type_kinds
  struct script_type_kind {
    std::string_view name;
    /// every type of the kind derives from this one
    std::string_view base_type;
  };
  std::span<const script_type_kind> script_type_kinds();

  /// one of the types that have a name, as the rule and an answer see it
  struct type_candidate {
    std::string_view assembly;
    bool driver_module = false;
    int32_t id = 0;
  };
  struct type_choice {
    size_t chosen = 0;
    /// the answer named one of the candidates' assemblies
    bool by_answer = false;
  };
  /// which of the types of one name is meant: the one in the assembly the answer names, or
  ///  with no such answer by the rule: one that is not a driver's module over one that is,
  ///  then by assembly name, so it is the same choice every run. candidates is not empty
  type_choice choose_type(std::span<const type_candidate> candidates, const std::string_view answer);

  /// a name that more than one loaded assembly has a type of
  struct shared_type_name {
    std::string name;
    /// the name of its kind
    std::string kind;
    /// the assemblies that have it: the first is the one the rule takes
    ostd::vector<const assembly*> assemblies;
    /// the assembly the answer names, when it is one of them
    std::string answer;
  };

  class type_cache {
   public:
    type_cache() = default;
    ~type_cache() = default;

    dotnet_type* cache_type(dotnet_host* host, int32_t dotnet_handle);
    void remove_type(int32_t dotnet_handle);

    void clear_cache(dotnet_host* interop);

    /// by full name. more than one loaded assembly may declare a type of the name: the
    ///  one an answer names is meant (set_choice), and with no answer choose_type's rule
    ///  decides and it is said, once, that the name is taken twice
    dotnet_type* get_type(const std::string_view name);
    dotnet_type* get_type(int32_t id);

    /// the answer for a name: the assembly whose type of that name is meant. an empty
    ///  assembly takes the answer away. an answer that names no assembly with such a type
    ///  is kept and not used
    void set_choice(const std::string_view name, const std::string_view assembly);
    std::string choice_of(const std::string_view name) const;
    const ostd::map<std::string, std::string>& choices() const { return answers; }

    /// the names of a listed kind that more than one loaded assembly has, by name
    const ostd::vector<shared_type_name>& shared_names(dotnet_host* host);

    /// another number whenever a type comes or goes, or an answer does
    uint64_t stamp() const { return changes; }

    [[nodiscard]] auto begin() { return cached_types.begin(); }
    [[nodiscard]] auto end() { return cached_types.end(); }
    [[nodiscard]] auto rbegin() { return cached_types.rbegin(); }
    [[nodiscard]] auto rend() { return cached_types.rend(); }

    [[nodiscard]] auto begin() const { return cached_types.begin(); }
    [[nodiscard]] auto end() const { return cached_types.end(); }
    [[nodiscard]] auto rbegin() const { return cached_types.rbegin(); }
    [[nodiscard]] auto rend() const { return cached_types.rend(); }

    auto size() const { return cached_types.size(); }

   private:
    ostd::map<int32_t, dotnet_type> cached_types;

    ostd::unordered_map<uint64_t, dotnet_type*> name_cache;
    ostd::unordered_map<int32_t, dotnet_type*> id_cache;

    /// full name to assembly name
    ostd::map<std::string, std::string> answers;
    uint64_t changes = 1;
    ostd::vector<shared_type_name> shared;
    /// the stamp shared was made at; 0 for never
    uint64_t shared_at = 0;
  };

}  // namespace other

#endif  // OTHER_SCRIPTING_DOTNET_TYPE_CACHE_HPP
