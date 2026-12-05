/**
 * \file script/scripting_environment.hpp
 **/
#ifndef OTHER_SCRIPTING_SCRIPT_SCRIPTING_ENVIRONMENT_HPP
#define OTHER_SCRIPTING_SCRIPT_SCRIPTING_ENVIRONMENT_HPP

#include "core/engine_stats.hpp"
#include "core/memory_pool.hpp"
#include "core/profiler.hpp"
#include "core/scope.hpp"
#include "core/subsystem.hpp"

#include "dotnet/dotnet_host.hpp"
#include "dotnet/dotnet_object.hpp"
#include "lua/lua_host.hpp"
#include "script/behavior.hpp"
#include "script/behavior_fields.hpp"
#include "script/script_object.hpp"

namespace other {

  class scripting_environment : public subsystem<scripting_environment> {
   public:
    scripting_environment() = default;
    virtual ~scripting_environment() = default;

    void initialize_script_environment(const config_table& configuration);

    void destroy_all_objects();
    void shutdown_script_environment();

    integer_t create_object(const std::string_view name);
    void destroy_object(integer_t id);
    /// names are labels, not identity: updates the object, its managed object, and its
    ///  behaviors' managed objects, which are named after it
    void rename_object(integer_t id, const std::string_view name);

    void dotnet_register_native_object(integer_t id, const std::string_view type_name);
    void dotnet_unregister_native_object(integer_t id);

    /// play-stop restore: managed instances survive the native scene rebuild - only their
    ///  native binding resets and re-establishes; no Awake/Remove fires
    void reset_dotnet_object_binding(integer_t id);
    void rebind_dotnet_object(integer_t id, void* native_handle);

    // template <typename T>
    // void register_native_object(string name, T&& value);

    script_object* get_object(integer_t id);

    /// DOTNET
    dotnet_host& get_dotnet_host() { return dotnet; }
    const dotnet_host& get_dotnet_host() const { return dotnet; }

    ref<assembly> load_dotnet_module(const std::string_view module_path);
    ref<assembly> get_dotnet_module(const std::string_view module_name);
    ref<assembly> get_dotnet_module_by_asset_path(const filepath& asset_path);
    void unload_dotnet_module(ref<assembly> module_id);
    void reset_dotnet_environment();

    bool dotnet_object_has_attribute(integer_t id, const std::string_view attr_name);
    bool dotnet_object_is_behavior(integer_t id);

    /// a behaviour of either language, by the name a scene's file has for it
    void attach_dotnet_behavior(integer_t parent_id, const std::string_view behavior_name);
    /// which scene object a script object is the scripts of, as its scene knows it
    void set_object_owner(integer_t id, uint64_t owner);

    /// the object's scene started or stopped playing: its enabled behaviours start or stop
    ///  running, and are told
    void set_object_playing(integer_t id, bool playing);
    /// a callback that goes to every behaviour of an object that should hear it: the updates
    ///  and what physics reports to running ones, render to enabled ones. a behaviour is told
    ///  to start before the first thing it hears after it began running
    void call_behaviors(integer_t id, behavior_callback callback, const void* data = nullptr);

    /// while one of these stands, what the behaviours that are called take is timed, C#'s
    ///  and Lua's apart, and they are counted. the clock is read only where the calls of one
    ///  language give way to the other's, so a stage of thousands costs two readings
    class behavior_timing {
     public:
      explicit behavior_timing(scripting_environment* env);
      ~behavior_timing();

      behavior_timing(const behavior_timing&) = delete;
      behavior_timing& operator=(const behavior_timing&) = delete;

     private:
      scripting_environment* scripts = nullptr;
    };

    /// whether a behaviour of the object has one of these callbacks (behavior_callback_bit),
    ///  running or not: what is costly to gather is not gathered for an object that has none
    bool hears(integer_t id, uint32_t callbacks);
    /// one bit for each callback a behaviour of the object is to hear as things stand:
    ///  those its type has written, and START only while a running one has yet to be started
    uint32_t heard_now(integer_t id);
    /// goes up when a behaviour is made, taken off or let go anywhere: who asked what
    ///  the objects hear asks again only when it has
    uint64_t behaviors_changed_count() const { return behaviors_changed; }
    /// each behaviour of the object that is running is asked, at once, and how many took
    ///  it comes back
    size_t send_message(integer_t id, const behavior_message& message);
    /// false when the object has no behaviour of that name
    bool set_behavior_enabled(integer_t parent_id, const std::string_view behavior_name, bool enabled);
    /// the runtime's handle to that behaviour; null when the object has none or it could
    ///  not be made
    void* get_behavior_instance(integer_t parent_id, const std::string_view behavior_name);
    /// the same for one language only, by the name its runtime knows the behaviour by:
    ///  what a script of that language is handed when it asks for a behaviour
    void* find_behavior_instance(integer_t parent_id, behavior_language language, const std::string_view runtime_name);
    /// while set, a behaviour that is made is not told it is awake. clearing it tells every
    ///  one that waited, in the order they were made: a scene is loaded whole before any
    ///  script in it runs. calls nest
    void defer_behavior_awake(bool defer);

    /// a behaviour's saved fields as a stream (behavior_fields.hpp): asked of its instance,
    ///  or what is kept for it while it has none. empty when the object has no such behaviour
    ostd::vector<uint8_t> capture_behavior_fields(integer_t parent_id, const std::string_view behavior_name);
    /// the stream's values given to the behaviour's instance, or kept until it has one.
    ///  resolve turns an object id in the stream into that object; without one the
    ///  environment's own is used
    void apply_behavior_fields(integer_t parent_id, const std::string_view behavior_name, std::span<const uint8_t> stream, const behavior_object_resolver& resolve = nullptr);
    /// how an object id is turned into an object when nobody says otherwise: after a
    ///  rebuild of the scripts, when the fields a behaviour had are given to its new instance
    void set_behavior_object_resolver(behavior_object_resolver resolve);
    /// the runtime's handle to a script object's own managed object; null when it has none
    void* get_object_instance(integer_t id);
    /// what the saved fields of a behaviour's type are, for whoever draws them. asked of the
    ///  runtime once for a type and kept until the type's assembly goes; none while the
    ///  behaviour has no instance
    const ostd::vector<behavior_field_description>& describe_behavior(integer_t parent_id, const std::string_view behavior_name);
    /// the same as its runtime wrote it, for one that reads the stream itself. empty where
    ///  describe_behavior has nothing
    std::span<const uint8_t> describe_behavior_stream(integer_t parent_id, const std::string_view behavior_name);
    void detach_dotnet_behavior(integer_t parent_id, const std::string_view behavior_name);
    void detach_all_dotnet_behaviors(integer_t parent_id);
    /// before an assembly's types go: what each behaviour of this type holds is kept for
    ///  the instance the next build makes. asked for every type of the assembly before any
    ///  is invalidated, since a field may hold a behaviour of another of its types
    void keep_dotnet_behavior_fields(int32_t dotnet_type_id);
    void invalidate_dotnet_script_objects_of_type(int32_t dotnet_type_id);
    /// every behaviour that has no instance is tried again, whatever its language: after
    ///  a build of the scripts, and after the project's Lua is run again
    void reattach_invalidated_dotnet_behaviors();
    /// before a runtime's behaviours all go, as when a Lua state is closed: what each holds
    ///  is kept, it is told it is going, and its entry stays for the next ones to be made from
    void retire_behaviors_of(behavior_language language);
    /// every behaviour written as one name is written as the other: one that is there is
    ///  made again under it, with what its fields held. how many there were
    size_t rename_behaviors(const std::string_view from, const std::string_view to);
    /// which assembly a type name that more than one has means, and "" to give the name
    ///  back to the rule. what was made from the type that was meant before is made again
    ///  from the one that is meant now, with what its fields held
    void choose_script_type(const std::string_view name, const std::string_view assembly);
    /// every answer at once, as a project has them: a name that is not among them goes
    ///  back to the rule
    void set_script_type_choices(std::span<const std::pair<std::string, std::string>> answers);
    /// while a language's runtime is expected and not there, a behaviour nobody has is kept
    ///  by its name and not called an error: a scene may be loaded before its project's Lua
    void expect_behavior_runtime(behavior_language language, bool expected);
    /// Lua's behaviours are there: each plain name that is C#'s and Lua's too is said, once
    void say_names_in_both();

    template <typename... Args>
    void attach_dotnet_object(integer_t id, const std::string_view type_name, Args&&... ctor_args) {
      PROFILE_SECTION("scripting_environment::attach_dotnet_object");
      script_object* obj = get_object(id);
      OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);

      // handle already attached object
      if (obj->dotnet_object != nullptr) {
        CORE_LOG_WARN("Script object with ID {} already has a .NET object attached. Detaching previous object.", id);
        detach_dotnet_object(id);
      }

      OTHER_ASSERT(obj->dotnet_object == nullptr, "Script object with ID {} already has a .NET object attached.", id);

      CORE_LOG_DEBUG("[script {}] creating .NET object [{} {}]", id, type_name, obj->name);
      obj->dotnet_object = dotnet.instantiate_managed_object(type_name, obj->name, std::forward<Args>(ctor_args)...);
      if (obj->dotnet_object != nullptr) {
        dotnet_register_native_object(id, type_name);
        obj->dotnet_object->load_fields();
        bind_object_to_runtime(obj);
      } else {
        CORE_LOG_ERROR("Failed to attach .NET object of type {} to script object with ID {}", type_name, id);
      }
    }

    template <typename R = void, typename... Args>
      requires std::is_same_v<R, void> || std::is_pointer_v<R> || std::is_trivial_v<R>
    R call_dotnet_method(integer_t id, const std::string_view function_name, Args&&... ctor_args) {
      script_object* obj = get_object(id);
      OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
      if (obj->dotnet_object != nullptr) {
        return call_method_impl<R>(obj, function_name, std::forward<Args>(ctor_args)...);
      } else {
        CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
        return default_return_value<R>();
      }
    }

    template <typename R = void, typename... Args>
    R call_static_dotnet_method(const std::string_view type_name, const std::string_view function_name, Args&&... ctor_args) {
      return dotnet.invoke_static<R>(type_name, function_name, std::forward<Args>(ctor_args)...);
    }

    template <typename FT>
      requires std::is_copy_constructible_v<FT>
    FT get_dotnet_field(integer_t id, const std::string_view field_name) {
      script_object* obj = get_object(id);
      OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
      if (obj->dotnet_object != nullptr) {
        return obj->dotnet_object->get_field<FT>(field_name);
      } else {
        CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
        return FT{};
      }
    }

    template <typename FT>
      requires std::is_copy_constructible_v<FT>
    void set_dotnet_field(integer_t id, const std::string_view field_name, const FT& value) {
      script_object* obj = get_object(id);
      OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
      if (obj->dotnet_object != nullptr) {
        obj->dotnet_object->set_field(field_name, value);
      } else {
        CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
      }
    }

    template <typename FT>
      requires std::is_copy_constructible_v<FT>
    FT get_dotnet_property(integer_t id, const std::string_view property_name) {
      script_object* obj = get_object(id);
      OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
      if (obj->dotnet_object != nullptr) {
        return obj->dotnet_object->get_property<FT>(property_name);
      } else {
        CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
        return FT{};
      }
    }

    template <typename T>
    T get_dotnet_attribute(integer_t id, const std::string_view attr_name, const std::string_view field_name) {
      script_object* obj = get_object(id);
      OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
      if (obj->dotnet_object != nullptr) {
        return obj->dotnet_object->get_attribute<T>(attr_name, field_name);
      } else {
        CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
        return T{};
      }
    }

    void detach_dotnet_object(integer_t id);
    /// END DOTNET

    /// LUA
    lua_host& get_lua_host() { return lua; }
    lua_script* load_lua_file(const std::string_view file_path);
    /// END LUA

    constexpr static inline size_t kMaxScriptObjects = memory_pool<script_object>::kMaxObjects;
    ref<assembly> dotnet_binding_assembly = nullptr;

   private:
    /// settles whose the behaviour is, makes it and has it join its parent. false, with
    ///  the handle left without an instance, when nobody has it or it is not a behaviour
    bool instantiate_behavior(script_object* parent, script_object::behavior_handle& handle);
    bool instantiate_dotnet_behavior(script_object* parent, script_object::behavior_handle& handle, const std::string& name);
    bool instantiate_made_behavior(script_object* parent, script_object::behavior_handle& handle, const std::string& name);
    /// the object as the handle's runtime knows it; null when that runtime has none for it
    void* object_handle(const script_object* parent, behavior_language language) const;
    void bind_object_to_runtime(script_object* obj);

    struct timed_calls {
      bool on = false;
      behavior_language language = behavior_language::DOTNET;
      std::chrono::steady_clock::time_point since;
      uint64_t calls = 0;
    };
    timed_calls timed;
    /// what has passed since the clock was last read is the language's that was being called
    void time_language(behavior_language next);

    /// the calls below take the behaviour's place in its parent's list and not a reference:
    ///  a callback may add or remove behaviours, which moves the list
    ///
    /// one callback, when the behaviour's type has written it. one that throws is switched off
    void call_behavior(script_object* parent, size_t index, behavior_callback callback, const void* data = nullptr);
    void wake_behavior(script_object* parent, size_t index);
    void set_behavior_running(script_object* parent, size_t index, bool running);
    /// told it is stopping and going, taken from its parent and its managed object
    ///  destroyed. its entry stays, without an instance
    void retire_behavior(script_object* parent, size_t index);
    ostd::vector<uint8_t> capture_fields(const script_object::behavior_handle& handle);
    void apply_fields(const script_object::behavior_handle& handle, std::span<const uint8_t> stream, const behavior_object_resolver& resolve);

    behavior_object_resolver object_resolver = nullptr;
    bool runtime_expected[static_cast<size_t>(behavior_language::NUM_LANGUAGES)] = {};
    uint64_t behaviors_changed = 0;
    /// the plain names both languages have that were said once
    ostd::set<std::string> names_said;
    /// by the name a behaviour's type is attached under
    ostd::map<std::string, ostd::vector<behavior_field_description>> descriptions;
    ostd::map<std::string, ostd::vector<uint8_t>> description_streams;

    uint32_t awake_deferrals = 0;
    ostd::vector<integer_t> waiting_to_wake;

    struct live_script_object {
      enum {
        LIVE,
        DESTROYED
      };
      int8_t status = DESTROYED;
      size_t index = 0;
      script_object* object = nullptr;
    };

    assembly_context* dotnet_load_context = nullptr;
    dotnet_host dotnet;

    lua_host lua;

    std::array<live_script_object, kMaxScriptObjects> live_objects = {};
    scope<memory_pool<script_object>> script_object_pool = nullptr;

    template <typename R, typename... Args>
      requires std::is_same_v<R, void>
    void call_method_impl(script_object* object, const std::string_view method_name, Args&&... args) {
      OTHER_ASSERT(object != nullptr, "Script object is null");
      object->dotnet_object->invoke<>(method_name, std::forward<Args>(args)...);
    }

    template <typename R, typename... Args>
      requires std::is_pointer_v<R> || std::is_trivial_v<R>
    R call_method_impl(script_object* object, const std::string_view method_name, Args&&... args) {
      OTHER_ASSERT(object != nullptr, "Script object is null");
      return object->dotnet_object->invoke<R>(method_name, std::forward<Args>(args)...);
    }

    template <typename R>
    R default_return_value() {
      if constexpr (std::is_same_v<R, void>) {
        return;
      } else if constexpr (std::is_pointer_v<R>) {
        return nullptr;
      } else {
        return R{};
      }
    }

    void invoke_static_method_with_args(const std::string_view type_name, const std::string_view method_name, const void** argv, const managed_type* arg_ts, size_t argc);
  };

}  // namespace other

OTHER_DEPENDENT_SUBSYSTEM(
  other::scripting_environment,
  subsystem_profile::kArena,
  subsystem_profile::kLogger,
  subsystem_profile::kFileSystem,
  subsystem_profile::kInputSystem,
  subsystem_profile::kTypeDatabase, );

#endif  // OTHER_SCRIPTING_SCRIPT_SCRIPTING_ENVIRONMENT_HPP