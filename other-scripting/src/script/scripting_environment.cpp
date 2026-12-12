/**
 * \file script/scripting_environment.cpp
 **/
#include "script/scripting_environment.hpp"

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "dotnet/dotnet_object.hpp"
#include "script/script_object.hpp"

namespace other {
  namespace {

    /// what runs behaviours of a language, once it has been handed over
    struct runtime_in_use {
      behavior_runtime table;
      behavior_maker maker;
      bool set = false;
      bool makes = false;
    };
    runtime_in_use runtimes[static_cast<size_t>(behavior_language::NUM_LANGUAGES)];

    /// the name a script gives each callback, for what is said when one throws
    constexpr std::string_view kCallbackNames[] = {
      "OnAwake",
      "OnEnable",
      "OnStart",
      "OnFixedUpdate",
      "OnUpdate",
      "OnLateUpdate",
      "OnRender",
      "OnCollisionEnter",
      "OnCollisionExit",
      "OnTriggerEnter",
      "OnTriggerExit",
      "OnJointBreak",
      "OnDisable",
      "OnDestroy",
    };
    static_assert(std::size(kCallbackNames) == static_cast<size_t>(behavior_callback::NUM_CALLBACKS), "a name for every behaviour callback");

    /// what the runtime calls to turn an object id into an object: context is the resolver
    void* resolve_object(void* context, uint64_t object_id) {
      const auto* resolve = static_cast<const behavior_object_resolver*>(context);
      return (*resolve)(object_id);
    }

    /// what a capture is given to write into before its size is known
    constexpr size_t kFieldStreamGuess = 1024;

    /// a behavior's managed object is named after its parent, so a rename has to rename it
    std::string behavior_object_name(const std::string_view parent_name, const std::string_view behavior_name) {
      return std::format("{}__behavior__{}", parent_name, behavior_name);
    }

  }  // namespace

  behavior_name split_behavior_name(const std::string_view written) {
    if (written.starts_with(kLuaBehaviorPrefix)) {
      return { .language = behavior_language::LUA, .name = written.substr(kLuaBehaviorPrefix.size()) };
    }
    if (written.starts_with(kDotnetBehaviorPrefix)) {
      return { .language = behavior_language::DOTNET, .name = written.substr(kDotnetBehaviorPrefix.size()) };
    }
    return { .language = std::nullopt, .name = written };
  }

  void set_behavior_runtime(const behavior_runtime* runtime) {
    set_behavior_runtime(behavior_language::DOTNET, runtime);
  }

  void set_behavior_runtime(behavior_language language, const behavior_runtime* runtime, const behavior_maker* maker) {
    runtime_in_use& in_use = runtimes[static_cast<size_t>(language)];
    in_use.set = runtime != nullptr;
    in_use.table = runtime != nullptr ? *runtime : behavior_runtime{};
    in_use.makes = runtime != nullptr && maker != nullptr;
    in_use.maker = in_use.makes ? *maker : behavior_maker{};
  }

  const behavior_runtime* get_behavior_runtime(behavior_language language) {
    const runtime_in_use& in_use = runtimes[static_cast<size_t>(language)];
    return in_use.set ? &in_use.table : nullptr;
  }

  const behavior_maker* get_behavior_maker(behavior_language language) {
    const runtime_in_use& in_use = runtimes[static_cast<size_t>(language)];
    return in_use.makes ? &in_use.maker : nullptr;
  }

  void scripting_environment::initialize_script_environment(const config_table& configuration) {
    PROFILE_SECTION("scripting_environment::initialize-script-environment");
    script_object_pool = make_scope<memory_pool<script_object>>();
    OTHER_ASSERT(script_object_pool != nullptr, "Failed to create script object memory pool.");

    std::ranges::fill(live_objects, live_script_object{});

    dotnet.load_host(configuration);
    dotnet.call_entry_point();

    dotnet_load_context = dotnet.create_assembly_context("Other-DotNet-Assembly-Context");
    OTHER_ASSERT(dotnet_load_context != nullptr, "Failed to create assembly context for .NET assemblies.");

    lua.load_host(configuration);
    lua.call_entry_point();
  }

  void scripting_environment::destroy_all_objects() {
    PROFILE_SECTION("scripting_environment::destroy_all_objects");
    for (auto& obj : live_objects) {
      if (obj.object != nullptr) {
        destroy_object(obj.index);
      }
    }
  }

  void scripting_environment::shutdown_script_environment() {
    // clang-format off
    OTHER_ASSERT(std::ranges::all_of(live_objects, [](const live_script_object& obj) { return obj.status == live_script_object::DESTROYED; }), 
                 "Script leaks detected");
    // clang-format on

    PROFILE_SECTION("scripting_environment::shutdown_script_environment");
    {
      if (dotnet_load_context == nullptr) {
        CORE_LOG_ERROR("DotNet load context is not initialized.");
      } else {
        dotnet_load_context->unload_all();
        dotnet.destroy_assembly_context(dotnet_load_context->get_handle());
      }
      dotnet_load_context = nullptr;
    }
    dotnet.unload_host();

    OTHER_ASSERT(script_object_pool != nullptr, "Script object memory pool is not initialized.");
    script_object_pool->clear();
    script_object_pool = nullptr;
  }

  integer_t scripting_environment::create_object(const std::string_view name) {
    OTHER_ASSERT(script_object_pool != nullptr, "Script object memory pool is not initialized.");
    auto [obj, idx] = script_object_pool->emplace();

    auto& live_obj = live_objects[idx];
    OTHER_ASSERT(live_obj.object == nullptr, "Script object at index {} is already allocated.", idx);
    live_obj.index = idx;

    obj.id = idx;
    obj.name = name;
    live_obj.object = &obj;
    live_obj.status = live_script_object::LIVE;
    CORE_LOG_DEBUG(" - created script object [{}:{}] with ID {}", name, idx, idx);

    return idx;
  }

  void scripting_environment::destroy_object(integer_t id) {
    OTHER_ASSERT(script_object_pool != nullptr, "Script object memory pool is not initialized.");
    PROFILE_SECTION("scripting_environment::destroy_object");
    /// may occur if object encountered error during creation/on reload
    /// \todo maybe be stricter about this?
    if (id < 0 || id >= kMaxScriptObjects) {
      return;
    }
    /// stale handles (hot reload, behaviors already detached) may point at freed slots
    if (live_objects[id].status != live_script_object::LIVE) {
      return;
    }

    CORE_LOG_DEBUG(" - destroying script object with ID {}", id);

    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);

    /// behaviors go with their parent, so their managed objects' names are free for reuse
    for (size_t i = obj->behavior_handles.size(); i-- > 0;) {
      retire_behavior(obj, i);
    }
    obj->behavior_handles.clear();
    ++behaviors_changed;

    if (obj->dotnet_object != nullptr) {
      CORE_LOG_DEBUG(" - destroying .NET object for script object with ID {}", id);
      detach_dotnet_object(id);
    }

    script_object_pool->free(id);
    live_objects[id].object = nullptr;
    live_objects[id].status = live_script_object::DESTROYED;
  }

  void scripting_environment::dotnet_register_native_object(integer_t id, const std::string_view type_name) {
    PROFILE_SECTION("scripting_environment::dotnet_register_native_object");
    auto* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);

    if (obj->dotnet_object == nullptr) {
      CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
      return;
    }

    native_string type_str = native_string::new_str(type_name);
    get_dotnet_host().interop().attach_native_object(id, obj->dotnet_object, type_str);
    native_string::free_str(type_str);
    obj->dotnet_native_registered = true;
  }

  void scripting_environment::dotnet_unregister_native_object(integer_t id) {
    PROFILE_SECTION("scripting_environment::dotnet_unregister_native_object");
    auto* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);

    if (obj->dotnet_object == nullptr) {
      CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
      return;
    }

    get_dotnet_host().interop().detach_native_object(id, obj->dotnet_object);
    obj->dotnet_native_registered = false;
  }

  script_object* scripting_environment::get_object(integer_t id) {
    OTHER_ASSERT(script_object_pool != nullptr, "Script object memory pool is not initialized.");
    OTHER_ASSERT(id >= 0 && id < kMaxScriptObjects, "Invalid script object ID: {}", id);
    return script_object_pool->at(id);
  }

  void scripting_environment::reset_dotnet_object_binding(integer_t id) {
    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
    if (obj->dotnet_object == nullptr) {
      return;
    }

    CORE_LOG_DEBUG("[script {}] resetting .NET native binding for [{}]", id, obj->name);
    obj->dotnet_object->invoke<>("ResetNativeHandle");
  }

  void scripting_environment::rename_object(integer_t id, const std::string_view name) {
    OTHER_ASSERT(!name.empty(), "Script object name cannot be empty.");
    PROFILE_SECTION("scripting_environment::rename_object");
    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
    if (obj->name == name) {
      return;
    }

    CORE_LOG_DEBUG("[script {}] renaming [{}] to [{}]", id, obj->name, name);
    obj->name = name;
    if (obj->dotnet_object != nullptr) {
      obj->dotnet_object->object_name = obj->name;
    }

    for (const script_object::behavior_handle& handle : obj->behavior_handles) {
      if (handle.managed != nullptr) {
        handle.managed->object_name = behavior_object_name(obj->name, handle.type_name);
      }
    }
  }

  void scripting_environment::rebind_dotnet_object(integer_t id, void* native_handle) {
    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
    if (obj->dotnet_object == nullptr) {
      return;
    }

    CORE_LOG_DEBUG("[script {}] rebinding .NET object [{}] to a new native handle", id, obj->name);
    obj->dotnet_object->invoke<>("RebindNativeHandle", native_handle);
  }

  ref<assembly> scripting_environment::load_dotnet_module(const std::string_view module_path) {
    OTHER_ASSERT(dotnet_load_context != nullptr, "DotNet load context is not initialized.");
    OTHER_ASSERT(!module_path.empty(), "Module path cannot be empty.");

    PROFILE_SECTION("scripting_environment::load-dotnet-module");
    if (!std::filesystem::exists(module_path)) {
      CORE_LOG_ERROR("Module file does not exist: {}", module_path);
      return nullptr;
    }

    ref<assembly> asm_ref = dotnet_load_context->load_assembly(module_path);
    if (asm_ref == nullptr) {
      CORE_LOG_ERROR("Failed to load assembly from path: {}", module_path);
    } else {
      CORE_LOG_DEBUG("Loaded assembly [{}:{}] from path: {}", asm_ref->get_handle(), asm_ref->get_name(), module_path);
    }

    return asm_ref;
  }

  ref<assembly> scripting_environment::get_dotnet_module(const std::string_view module_name) {
    OTHER_ASSERT(dotnet_load_context != nullptr, "DotNet load context is not initialized.");
    OTHER_ASSERT(!module_name.empty(), "Module name cannot be empty.");
    return dotnet_load_context->get_assembly_by_name(module_name);
  }

  ref<assembly> scripting_environment::get_dotnet_module_by_asset_path(const filepath& asset_path) {
    OTHER_ASSERT(dotnet_load_context != nullptr, "DotNet load context is not initialized.");
    OTHER_ASSERT(!asset_path.empty(), "Asset path cannot be empty.");
    return dotnet_load_context->get_assembly_by_id(FNV(asset_path.string()));
  }

  void scripting_environment::unload_dotnet_module(ref<assembly> module) {
    OTHER_ASSERT(dotnet_load_context != nullptr, "DotNet load context is not initialized.");
    PROFILE_SECTION("scripting_environment::unload_dotnet_module");
    dotnet_load_context->unload_assembly(module->get_handle());
    dotnet_load_context->remove_assembly(module->get_handle());

    if (dotnet_load_context->num_assemblies() == 0) {
      CORE_LOG_DEBUG("All assemblies unloaded from .NET context [{}:{}]", dotnet_load_context->get_handle(), dotnet_load_context->get_name());
      reset_dotnet_environment();
    }
  }

  void scripting_environment::reset_dotnet_environment() {
    PROFILE_SECTION("scripting_environment::reset_dotnet_environment");
    natural_t context_handle = dotnet_load_context ? dotnet_load_context->get_handle() : 0;
    dotnet_load_context = nullptr;
    dotnet.destroy_assembly_context(context_handle);

    dotnet_load_context = dotnet.create_assembly_context("Other-DotNet-Assembly-Context");
    OTHER_ASSERT(dotnet_load_context != nullptr, "Failed to create assembly context for .NET assemblies.");
  }

  bool scripting_environment::dotnet_object_has_attribute(integer_t id, const std::string_view attr_name) {
    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
    if (obj->dotnet_object != nullptr) {
      return obj->dotnet_object->has_attribute(attr_name);
    } else {
      CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
      return false;
    }
  }

  bool scripting_environment::dotnet_object_is_behavior(integer_t id) {
    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);
    if (obj->dotnet_object != nullptr) {
      return obj->dotnet_object->is_behavior();
    } else {
      CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
      return false;
    }
  }

  void scripting_environment::attach_dotnet_behavior(integer_t parent_id, const std::string_view behavior_name) {
    PROFILE_SECTION("scripting_environment::attach_dotnet_behavior");

    script_object* parent = get_object(parent_id);
    OTHER_ASSERT(parent != nullptr, "Script object with ID {} does not exist.", parent_id);
    /// a parent can lack its managed object (type missing, constructor threw); the behavior is
    ///  dropped with an error instead of taking the process down mid-load
    if (parent->dotnet_object == nullptr) {
      CORE_LOG_ERROR("Cannot attach behavior '{}' to '{}': script object with ID {} has no .NET object attached.", behavior_name, parent->name, parent_id);
      return;
    }

    /// re-applying a scene document to a surviving object (play-stop restore) re-adds
    ///  behaviors that never detached - attach is idempotent per type
    auto existing = std::find_if(parent->behavior_handles.begin(), parent->behavior_handles.end(), [&behavior_name](const script_object::behavior_handle& handle) {
      return handle.type_name == behavior_name;
    });
    if (existing != parent->behavior_handles.end()) {
      CORE_LOG_DEBUG("[script {}] behavior '{}' already attached", parent_id, behavior_name);
      return;
    }

    CORE_LOG_DEBUG("[script {}] attaching behavior '{}' to object '{}'", parent_id, behavior_name, parent->name);

    /// kept without an instance when the type is missing (the project assembly failed to
    ///  build): a saved scene still names the behavior, and the next assembly refresh retries it
    script_object::behavior_handle handle = { .type_name = std::string(behavior_name) };
    const bool made = instantiate_behavior(parent, handle);
    parent->behavior_handles.push_back(std::move(handle));
    if (!made) {
      return;
    }

    CORE_LOG_DEBUG("[script {}] behavior '{}' attached", parent_id, behavior_name);
    if (awake_deferrals > 0) {
      waiting_to_wake.push_back(parent_id);
    } else {
      wake_behavior(parent, parent->behavior_handles.size() - 1);
    }
  }

  void scripting_environment::set_object_owner(integer_t id, uint64_t owner) {
    script_object* obj = get_object(id);
    if (obj == nullptr || obj->owner == owner) {
      return;
    }
    obj->owner = owner;

    /// a runtime with no object of its own knows a scene object by its id, and gave it to
    ///  each behaviour when it joined: a scene put back after a play has made the object
    ///  again, so they join the one it is now. .NET's are told through its own object
    for (script_object::behavior_handle& handle : obj->behavior_handles) {
      if (handle.language == behavior_language::DOTNET || handle.instance == nullptr) {
        continue;
      }
      const behavior_runtime* runtime = get_behavior_runtime(handle.language);
      if (runtime == nullptr || runtime->attach == nullptr) {
        continue;
      }
      uint32_t callbacks = 0;
      if (!runtime->attach(object_handle(obj, handle.language), handle.instance, handle.type_name.c_str(), &callbacks)) {
        CORE_LOG_ERROR("The behavior '{}' on '{}' could not be given its object again.", handle.type_name, obj->name);
      }
    }
  }

  void scripting_environment::expect_behavior_runtime(behavior_language language, bool expected) {
    runtime_expected[static_cast<size_t>(language)] = expected;
  }

  void* scripting_environment::object_handle(const script_object* parent, behavior_language language) const {
    if (language == behavior_language::DOTNET) {
      return parent->dotnet_object != nullptr ? parent->dotnet_object->managed_object : nullptr;
    }
    /// a runtime with no object of its own knows a scene object by its id
    return reinterpret_cast<void*>(static_cast<uintptr_t>(parent->owner));
  }

  bool scripting_environment::instantiate_behavior(script_object* parent, script_object::behavior_handle& handle) {
    PROFILE_SECTION("scripting_environment::instantiate_behavior");
    const behavior_name named = split_behavior_name(handle.type_name);
    const std::string name{ named.name };
    const behavior_maker* lua_maker = get_behavior_maker(behavior_language::LUA);
    const bool in_dotnet = dotnet.get_type_cache() != nullptr && dotnet.get_type_cache()->get_type(name) != nullptr;
    const bool in_lua = lua_maker != nullptr && lua_maker->has != nullptr && lua_maker->has(name.c_str());

    /// a plain name is C#'s where C# has it
    handle.language = named.language.value_or(in_dotnet || !in_lua ? behavior_language::DOTNET : behavior_language::LUA);
    /// Lua's state may not be there yet: a scene is loaded before the project's Lua runs
    handle.in_both = !named.language.has_value() && in_dotnet && (in_lua || (lua_maker == nullptr && runtime_expected[static_cast<size_t>(behavior_language::LUA)]));
    if (!named.language.has_value() && in_dotnet && in_lua && names_said.insert(name).second) {
      CORE_LOG_WARN("The behavior '{}' on '{}' is written in both C# and Lua, and C#'s is the one used. Write it as 'lua:{}' or 'C#:{}' to say which.", name, parent->name, name, name);
    }

    if (handle.language == behavior_language::LUA) {
      return instantiate_made_behavior(parent, handle, name);
    }
    if (!in_dotnet && !named.language.has_value() && lua_maker == nullptr && runtime_expected[static_cast<size_t>(behavior_language::LUA)]) {
      /// it may be Lua's, whose state is not there yet: tried again when it is
      CORE_LOG_DEBUG("Behavior '{}' is kept by name for '{}' until the project's Lua has run.", name, parent->name);
      return false;
    }
    return instantiate_dotnet_behavior(parent, handle, name);
  }

  bool scripting_environment::instantiate_made_behavior(script_object* parent, script_object::behavior_handle& handle, const std::string& name) {
    const behavior_runtime* runtime = get_behavior_runtime(handle.language);
    const behavior_maker* maker = get_behavior_maker(handle.language);
    if (runtime == nullptr || maker == nullptr) {
      if (runtime_expected[static_cast<size_t>(handle.language)]) {
        CORE_LOG_DEBUG("Behavior '{}' is kept by name for '{}' until the project's Lua has run.", handle.type_name, parent->name);
      } else {
        CORE_LOG_ERROR("Behavior '{}' was not made for '{}': the project has no Lua behaviors.", handle.type_name, parent->name);
      }
      return false;
    }

    void* const instance = maker->create(name.c_str());
    if (instance == nullptr) {
      CORE_LOG_ERROR("The project's Lua has no behavior '{}': it was not made for '{}'.", name, parent->name);
      return false;
    }

    uint32_t callbacks = 0;
    if (!runtime->attach(object_handle(parent, handle.language), instance, handle.type_name.c_str(), &callbacks)) {
      CORE_LOG_ERROR("'{}' is not a behavior: it was not attached to '{}'.", handle.type_name, parent->name);
      maker->destroy(instance);
      return false;
    }

    handle.managed = nullptr;
    handle.instance = instance;
    handle.callbacks = callbacks;
    ++behaviors_changed;
    handle.awake = false;
    handle.running = false;
    handle.started = false;
    runtime->set_enabled(handle.instance, handle.enabled);
    return true;
  }

  bool scripting_environment::instantiate_dotnet_behavior(script_object* parent, script_object::behavior_handle& handle, const std::string& name) {
    PROFILE_SECTION("scripting_environment::instantiate_dotnet_behavior");
    const behavior_runtime* runtime = get_behavior_runtime();
    if (runtime == nullptr) {
      CORE_LOG_ERROR("Behavior '{}' was not made for '{}': no script runtime has been handed to the engine.", handle.type_name, parent->name);
      return false;
    }

    dotnet_object* behavior_dotnet_obj = dotnet.instantiate_managed_object(name, behavior_object_name(parent->name, name));
    if (behavior_dotnet_obj == nullptr) {
      CORE_LOG_ERROR("Failed to instantiate .NET behavior object of type '{}' for '{}'", handle.type_name, parent->name);
      return false;
    }

    uint32_t callbacks = 0;
    if (!runtime->attach(parent->dotnet_object->managed_object, behavior_dotnet_obj->managed_object, handle.type_name.c_str(), &callbacks)) {
      CORE_LOG_ERROR("'{}' is not a behavior: it was not attached to '{}'.", handle.type_name, parent->name);
      dotnet.destroy_managed_object(behavior_dotnet_obj);
      return false;
    }

    handle.managed = behavior_dotnet_obj;
    handle.instance = behavior_dotnet_obj->managed_object;
    handle.callbacks = callbacks;
    ++behaviors_changed;
    handle.awake = false;
    handle.running = false;
    handle.started = false;
    /// a script reads its own copy of the switch
    runtime->set_enabled(handle.instance, handle.enabled);
    return true;
  }

  void scripting_environment::bind_object_to_runtime(script_object* obj) {
    const behavior_runtime* runtime = get_behavior_runtime();
    if (runtime != nullptr && obj->dotnet_object != nullptr) {
      runtime->bind_object(obj->dotnet_object->managed_object, obj->id);
    }
  }

  scripting_environment::behavior_timing::behavior_timing(scripting_environment* env) {
    /// a stage begun inside another is the outer one's
    if (env == nullptr || env->timed.on) {
      return;
    }
    scripts = env;
    scripts->timed = { .on = true, .language = behavior_language::DOTNET, .since = std::chrono::steady_clock::now(), .calls = 0 };
  }

  scripting_environment::behavior_timing::~behavior_timing() {
    if (scripts == nullptr) {
      return;
    }
    /// a stage that called nothing took nothing: what lies between two readings of the
    ///  clock is not a behaviour's
    if (scripts->timed.calls > 0) {
      scripts->time_language(scripts->timed.language);
      OTHER_STAT_COUNT("scripts.calls", scripts->timed.calls);
    }
    scripts->timed.on = false;
  }

  void scripting_environment::time_language(behavior_language next) {
    static const std::array<engine_stats::stat_id, static_cast<size_t>(behavior_language::NUM_LANGUAGES)> kTimes = {
      engine_stats::get().find_or_add("scene.scripts-csharp", engine_stats::kind::TIME),
      engine_stats::get().find_or_add("scene.scripts-lua", engine_stats::kind::TIME),
    };
    const auto now = std::chrono::steady_clock::now();
    engine_stats::get().add_seconds(kTimes[static_cast<size_t>(timed.language)], std::chrono::duration<double>(now - timed.since).count());
    timed.language = next;
    timed.since = now;
  }

  void scripting_environment::call_behavior(script_object* parent, size_t index, behavior_callback callback, const void* data) {
    if (index >= parent->behavior_handles.size()) {
      return;
    }
    const behavior_runtime* runtime = get_behavior_runtime(parent->behavior_handles[index].language);
    if (runtime == nullptr) {
      return;
    }

    void* const instance = parent->behavior_handles[index].instance;
    if (instance == nullptr || (parent->behavior_handles[index].callbacks & behavior_callback_bit(callback)) == 0) {
      return;
    }
    if (timed.on) {
      ++timed.calls;
      if (parent->behavior_handles[index].language != timed.language) {
        time_language(parent->behavior_handles[index].language);
      }
    }
    if (runtime->call(instance, static_cast<int32_t>(callback), data)) {
      return;
    }

    /// the script has logged what it threw. a behavior that throws is switched off, so
    ///  this is said once and not once a frame; found again because the list may have moved
    for (script_object::behavior_handle& handle : parent->behavior_handles) {
      if (handle.instance != instance) {
        continue;
      }
      CORE_LOG_ERROR("The behavior '{}' on '{}' threw in {} and is switched off. Set Enabled on it to run it again.", handle.type_name, parent->name, kCallbackNames[static_cast<size_t>(callback)]);
      handle.enabled = false;
      handle.running = false;
      runtime->set_enabled(instance, false);
    }
  }

  void scripting_environment::wake_behavior(script_object* parent, size_t index) {
    if (index >= parent->behavior_handles.size() || parent->behavior_handles[index].instance == nullptr || parent->behavior_handles[index].awake) {
      return;
    }

    void* const instance = parent->behavior_handles[index].instance;
    parent->behavior_handles[index].awake = true;
    call_behavior(parent, index, behavior_callback::AWAKE);

    /// one made while its scene plays begins running at once
    if (index < parent->behavior_handles.size() && parent->behavior_handles[index].instance == instance && parent->playing && parent->behavior_handles[index].enabled) {
      set_behavior_running(parent, index, true);
    }
  }

  void scripting_environment::set_behavior_running(script_object* parent, size_t index, bool running) {
    if (index >= parent->behavior_handles.size()) {
      return;
    }

    script_object::behavior_handle& handle = parent->behavior_handles[index];
    if (handle.instance == nullptr || !handle.awake || handle.running == running) {
      return;
    }

    if (running) {
      handle.running = true;
      handle.started = false;
      call_behavior(parent, index, behavior_callback::ENABLE);
      return;
    }

    void* const instance = handle.instance;
    call_behavior(parent, index, behavior_callback::DISABLE);
    if (index < parent->behavior_handles.size() && parent->behavior_handles[index].instance == instance) {
      parent->behavior_handles[index].running = false;
      parent->behavior_handles[index].started = false;
    }
  }

  void scripting_environment::retire_behavior(script_object* parent, size_t index) {
    if (index >= parent->behavior_handles.size() || parent->behavior_handles[index].instance == nullptr) {
      return;
    }

    void* const instance = parent->behavior_handles[index].instance;
    set_behavior_running(parent, index, false);
    if (index < parent->behavior_handles.size() && parent->behavior_handles[index].instance == instance && parent->behavior_handles[index].awake) {
      call_behavior(parent, index, behavior_callback::DESTROY);
    }
    if (index >= parent->behavior_handles.size() || parent->behavior_handles[index].instance != instance) {
      return;
    }

    script_object::behavior_handle& handle = parent->behavior_handles[index];
    if (const behavior_runtime* runtime = get_behavior_runtime(handle.language); runtime != nullptr && (handle.language != behavior_language::DOTNET || parent->dotnet_object != nullptr)) {
      runtime->detach(object_handle(parent, handle.language), instance);
    }
    if (const behavior_maker* maker = get_behavior_maker(handle.language); maker != nullptr && maker->destroy != nullptr) {
      maker->destroy(instance);
    }
    dotnet_object* const managed = handle.managed;
    handle.managed = nullptr;
    handle.instance = nullptr;
    handle.callbacks = 0;
    ++behaviors_changed;
    handle.awake = false;
    handle.running = false;
    handle.started = false;
    if (managed != nullptr) {
      dotnet.destroy_managed_object(managed);
    }
  }

  void scripting_environment::set_object_playing(integer_t id, bool playing) {
    PROFILE_SECTION("scripting_environment::set_object_playing");
    script_object* parent = get_object(id);
    if (parent == nullptr) {
      return;
    }

    parent->playing = playing;
    for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
      set_behavior_running(parent, i, playing && parent->behavior_handles[i].enabled);
    }
  }

  bool scripting_environment::hears(integer_t id, const uint32_t callbacks) {
    const script_object* parent = get_object(id);
    if (parent == nullptr) {
      return false;
    }
    for (const script_object::behavior_handle& handle : parent->behavior_handles) {
      if (handle.instance != nullptr && (handle.callbacks & callbacks) != 0) {
        return true;
      }
    }
    return false;
  }

  uint32_t scripting_environment::heard_now(integer_t id) {
    const script_object* parent = get_object(id);
    if (parent == nullptr) {
      return 0;
    }
    constexpr uint32_t kStart = behavior_callback_bit(behavior_callback::START);
    uint32_t heard = 0;
    for (const script_object::behavior_handle& handle : parent->behavior_handles) {
      if (handle.instance == nullptr) {
        continue;
      }
      heard |= handle.callbacks & ~kStart;
      if (handle.running && !handle.started && (handle.callbacks & kStart) != 0) {
        heard |= kStart;
      }
    }
    return heard;
  }

  void scripting_environment::call_behaviors(integer_t id, behavior_callback callback, const void* data) {
    script_object* parent = get_object(id);
    if (parent == nullptr || parent->behavior_handles.empty()) {
      return;
    }
    PROFILE_SECTION_VERBOSE("scripting_environment::call_behaviors");

    const bool to_enabled = callback == behavior_callback::RENDER;
    for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
      const script_object::behavior_handle& handle = parent->behavior_handles[i];
      if (handle.instance == nullptr || !handle.awake || (handle.callbacks & (behavior_callback_bit(callback) | behavior_callback_bit(behavior_callback::START))) == 0) {
        continue;
      }
      if (to_enabled) {
        if (handle.enabled) {
          call_behavior(parent, i, callback, data);
        }
        continue;
      }
      if (!handle.running) {
        continue;
      }

      if (!handle.started) {
        void* const instance = handle.instance;
        parent->behavior_handles[i].started = true;
        call_behavior(parent, i, behavior_callback::START);
        if (i >= parent->behavior_handles.size() || parent->behavior_handles[i].instance != instance || !parent->behavior_handles[i].running) {
          continue;
        }
      }
      call_behavior(parent, i, callback, data);
    }
  }

  size_t scripting_environment::send_message(integer_t id, const behavior_message& message) {
    script_object* parent = get_object(id);
    if (parent == nullptr || message.name == nullptr) {
      return 0;
    }
    PROFILE_SECTION("scripting_environment::send_message");

    /// the instances as they are now: what takes it may add a behaviour or take one off
    struct asked_behavior {
      void* instance = nullptr;
      behavior_language language = behavior_language::DOTNET;
    };
    ostd::vector<asked_behavior> asked;
    for (const script_object::behavior_handle& handle : parent->behavior_handles) {
      if (handle.instance != nullptr && handle.awake && handle.running) {
        asked.push_back({ .instance = handle.instance, .language = handle.language });
      }
    }
    size_t took = 0;
    for (const asked_behavior& one : asked) {
      /// found again: one that went while an earlier one answered is not asked
      parent = get_object(id);
      if (parent == nullptr) {
        break;
      }
      const behavior_runtime* runtime = get_behavior_runtime(one.language);
      const bool still_there = std::ranges::any_of(parent->behavior_handles, [&one](const script_object::behavior_handle& handle) -> bool {
        return handle.instance == one.instance && handle.language == one.language && handle.running;
      });
      if (still_there && runtime != nullptr && runtime->message != nullptr && runtime->message(one.instance, &message)) {
        ++took;
      }
    }
    return took;
  }

  bool scripting_environment::set_behavior_enabled(integer_t parent_id, const std::string_view behavior_name, bool enabled) {
    script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return false;
    }

    for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
      script_object::behavior_handle& handle = parent->behavior_handles[i];
      if (handle.type_name != behavior_name) {
        continue;
      }

      handle.enabled = enabled;
      if (const behavior_runtime* runtime = get_behavior_runtime(handle.language); runtime != nullptr && handle.instance != nullptr) {
        runtime->set_enabled(handle.instance, enabled);
      }
      set_behavior_running(parent, i, enabled && parent->playing);
      return true;
    }
    return false;
  }

  void* scripting_environment::get_behavior_instance(integer_t parent_id, const std::string_view behavior_name) {
    script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return nullptr;
    }

    const auto found = std::ranges::find(parent->behavior_handles, behavior_name, &script_object::behavior_handle::type_name);
    return found != parent->behavior_handles.end() ? found->instance : nullptr;
  }

  void* scripting_environment::find_behavior_instance(integer_t parent_id, behavior_language language, const std::string_view runtime_name) {
    script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return nullptr;
    }

    for (const script_object::behavior_handle& handle : parent->behavior_handles) {
      if (handle.instance != nullptr && handle.language == language && split_behavior_name(handle.type_name).name == runtime_name) {
        return handle.instance;
      }
    }
    return nullptr;
  }

  void scripting_environment::defer_behavior_awake(bool defer) {
    if (defer) {
      ++awake_deferrals;
      return;
    }

    OTHER_ASSERT(awake_deferrals > 0, "Behavior awake was not deferred.");
    if (--awake_deferrals > 0) {
      return;
    }

    /// taken first: a behavior that wakes may make others, which then wake at once
    const ostd::vector<integer_t> waiting = std::move(waiting_to_wake);
    waiting_to_wake.clear();
    for (const integer_t parent_id : waiting) {
      if (parent_id < 0 || static_cast<size_t>(parent_id) >= kMaxScriptObjects || live_objects[parent_id].status != live_script_object::LIVE) {
        continue;
      }
      script_object* parent = get_object(parent_id);
      for (size_t i = 0; parent != nullptr && i < parent->behavior_handles.size(); ++i) {
        wake_behavior(parent, i);
      }
    }
  }

  ostd::vector<uint8_t> scripting_environment::capture_fields(const script_object::behavior_handle& handle) {
    const behavior_runtime* runtime = get_behavior_runtime(handle.language);
    if (runtime == nullptr || runtime->capture == nullptr || handle.instance == nullptr) {
      return handle.fields;
    }
    PROFILE_SECTION("scripting_environment::capture_fields");

    ostd::vector<uint8_t> stream(kFieldStreamGuess);
    int32_t size = runtime->capture(handle.instance, stream.data(), static_cast<int32_t>(stream.size()));
    if (size > static_cast<int32_t>(stream.size())) {
      stream.resize(static_cast<size_t>(size));
      size = runtime->capture(handle.instance, stream.data(), static_cast<int32_t>(stream.size()));
    }
    stream.resize(size > 0 && size <= static_cast<int32_t>(stream.size()) ? static_cast<size_t>(size) : 0);
    return stream;
  }

  void scripting_environment::apply_fields(const script_object::behavior_handle& handle, std::span<const uint8_t> stream, const behavior_object_resolver& resolve) {
    const behavior_runtime* runtime = get_behavior_runtime(handle.language);
    if (runtime == nullptr || runtime->apply == nullptr || handle.instance == nullptr || stream.empty()) {
      return;
    }
    PROFILE_SECTION("scripting_environment::apply_fields");

    /// the resolvers give .NET's objects: another runtime knows an object by its id alone
    if (handle.language != behavior_language::DOTNET) {
      runtime->apply(handle.instance, stream.data(), static_cast<int32_t>(stream.size()), nullptr, nullptr);
      return;
    }

    const behavior_object_resolver& used = resolve != nullptr ? resolve : object_resolver;
    if (used != nullptr) {
      runtime->apply(handle.instance, stream.data(), static_cast<int32_t>(stream.size()), &resolve_object, const_cast<behavior_object_resolver*>(&used));
    } else {
      runtime->apply(handle.instance, stream.data(), static_cast<int32_t>(stream.size()), nullptr, nullptr);
    }
  }

  ostd::vector<uint8_t> scripting_environment::capture_behavior_fields(integer_t parent_id, const std::string_view behavior_name) {
    script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return {};
    }

    const auto found = std::ranges::find(parent->behavior_handles, behavior_name, &script_object::behavior_handle::type_name);
    return found != parent->behavior_handles.end() ? capture_fields(*found) : ostd::vector<uint8_t>{};
  }

  void scripting_environment::apply_behavior_fields(integer_t parent_id, const std::string_view behavior_name, std::span<const uint8_t> stream, const behavior_object_resolver& resolve) {
    script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return;
    }

    const auto found = std::ranges::find(parent->behavior_handles, behavior_name, &script_object::behavior_handle::type_name);
    if (found == parent->behavior_handles.end()) {
      return;
    }
    /// no instance to give them to: kept, so a save writes them back and a rebuild that
    ///  brings the type applies them
    if (found->instance == nullptr) {
      found->fields.assign(stream.begin(), stream.end());
      return;
    }
    if (found->in_both) {
      found->given.assign(stream.begin(), stream.end());
    }
    apply_fields(*found, stream, resolve);
  }

  const ostd::vector<behavior_field_description>& scripting_environment::describe_behavior(integer_t parent_id, const std::string_view behavior_name) {
    static const ostd::vector<behavior_field_description> kNone = {};
    script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return kNone;
    }

    const auto handle = std::ranges::find(parent->behavior_handles, behavior_name, &script_object::behavior_handle::type_name);
    if (handle == parent->behavior_handles.end() || handle->instance == nullptr) {
      return kNone;
    }
    const behavior_runtime* runtime = get_behavior_runtime(handle->language);
    if (runtime == nullptr || runtime->describe == nullptr) {
      return kNone;
    }
    if (const auto known = descriptions.find(handle->type_name); known != descriptions.end()) {
      return known->second;
    }
    PROFILE_SECTION("scripting_environment::describe_behavior");

    ostd::vector<uint8_t> stream(kFieldStreamGuess);
    int32_t size = runtime->describe(handle->instance, stream.data(), static_cast<int32_t>(stream.size()));
    if (size > static_cast<int32_t>(stream.size())) {
      stream.resize(static_cast<size_t>(size));
      size = runtime->describe(handle->instance, stream.data(), static_cast<int32_t>(stream.size()));
    }
    stream.resize(size > 0 && size <= static_cast<int32_t>(stream.size()) ? static_cast<size_t>(size) : 0);

    ostd::vector<behavior_field_description>& described = descriptions[handle->type_name];
    if (!behavior_fields::read_description(stream, described)) {
      CORE_LOG_ERROR("What the fields of the behavior '{}' are could not be read.", handle->type_name);
    }
    description_streams[handle->type_name] = std::move(stream);
    return described;
  }

  std::span<const uint8_t> scripting_environment::describe_behavior_stream(integer_t parent_id, const std::string_view behavior_name) {
    /// asked through describe_behavior, which says what it has once and keeps it
    (void)describe_behavior(parent_id, behavior_name);
    const script_object* parent = get_object(parent_id);
    if (parent == nullptr) {
      return {};
    }
    const auto handle = std::ranges::find(parent->behavior_handles, behavior_name, &script_object::behavior_handle::type_name);
    if (handle == parent->behavior_handles.end() || handle->instance == nullptr) {
      return {};
    }
    const auto kept = description_streams.find(handle->type_name);
    return kept != description_streams.end() ? std::span<const uint8_t>{ kept->second } : std::span<const uint8_t>{};
  }

  void scripting_environment::set_behavior_object_resolver(behavior_object_resolver resolve) {
    object_resolver = std::move(resolve);
  }

  void* scripting_environment::get_object_instance(integer_t id) {
    if (id < 0 || static_cast<size_t>(id) >= kMaxScriptObjects || live_objects[id].status != live_script_object::LIVE) {
      return nullptr;
    }
    const script_object* obj = get_object(id);
    return obj != nullptr && obj->dotnet_object != nullptr ? obj->dotnet_object->managed_object : nullptr;
  }

  void scripting_environment::detach_dotnet_behavior(integer_t parent_id, const std::string_view behavior_name) {
    PROFILE_SECTION("scripting_environment::detach_dotnet_behavior");

    script_object* parent = get_object(parent_id);
    OTHER_ASSERT(parent != nullptr, "Script object with ID {} does not exist.", parent_id);

    CORE_LOG_DEBUG("[script {}] detaching behavior '{}' from object '{}'", parent_id, behavior_name, parent->name);

    auto it = std::find_if(parent->behavior_handles.begin(), parent->behavior_handles.end(), [&behavior_name](const script_object::behavior_handle& handle) {
      return handle.type_name == behavior_name;
    });
    if (it == parent->behavior_handles.end()) {
      CORE_LOG_WARN("Behavior '{}' not found on script object with ID {}", behavior_name, parent_id);
      return;
    }

    retire_behavior(parent, static_cast<size_t>(it - parent->behavior_handles.begin()));

    /// found again: what the behavior was told as it went may have moved the list
    it = std::find_if(parent->behavior_handles.begin(), parent->behavior_handles.end(), [&behavior_name](const script_object::behavior_handle& handle) {
      return handle.type_name == behavior_name;
    });
    if (it != parent->behavior_handles.end()) {
      parent->behavior_handles.erase(it);
      ++behaviors_changed;
    }
    CORE_LOG_DEBUG("[script {}] behavior '{}' detached", parent_id, behavior_name);
  }

  void scripting_environment::detach_all_dotnet_behaviors(integer_t parent_id) {
    PROFILE_SECTION("scripting_environment::detach_all_dotnet_behaviors");

    script_object* parent = get_object(parent_id);
    OTHER_ASSERT(parent != nullptr, "Script object with ID {} does not exist.", parent_id);

    CORE_LOG_DEBUG("[script {}] detaching all behaviors from object '{}'", parent_id, parent->name);
    for (size_t i = parent->behavior_handles.size(); i-- > 0;) {
      retire_behavior(parent, i);
    }
    parent->behavior_handles.clear();
    ++behaviors_changed;
  }

  void scripting_environment::keep_dotnet_behavior_fields(int32_t dotnet_type_id) {
    PROFILE_SECTION("scripting_environment::keep_dotnet_behavior_fields");
    const dotnet_type* kept_type = dotnet.get_type_cache()->get_type(dotnet_type_id);
    if (kept_type == nullptr) {
      return;
    }

    const std::string type_class_name = kept_type->class_name();
    const std::string type_full_name = kept_type->full_name();
    for (auto& live_obj : live_objects) {
      if (live_obj.status != live_script_object::LIVE || live_obj.object == nullptr) {
        continue;
      }
      for (script_object::behavior_handle& handle : live_obj.object->behavior_handles) {
        const std::string_view name = split_behavior_name(handle.type_name).name;
        if (handle.instance != nullptr && handle.language == behavior_language::DOTNET && (name == type_class_name || name == type_full_name)) {
          handle.fields = capture_fields(handle);
        }
      }
    }
  }

  void scripting_environment::invalidate_dotnet_script_objects_of_type(int32_t dotnet_type_id) {
    PROFILE_SECTION("scripting_environment::invalidate_dotnet_script_objects_of_type");
    CORE_LOG_DEBUG("Invalidating script objects with .NET type ID {}", dotnet_type_id);

    /// behaviors must be removed through the parent, or the native-side-only destroy roots
    ///  the unloading assembly; the handle stays invalid until reattach restores it
    if (dotnet_type* invalidated_type = dotnet.get_type_cache()->get_type(dotnet_type_id); invalidated_type != nullptr) {
      const std::string type_class_name = invalidated_type->class_name();
      const std::string type_full_name = invalidated_type->full_name();
      /// the next build's type may have other fields
      descriptions.erase(type_class_name);
      descriptions.erase(type_full_name);
      description_streams.erase(type_class_name);
      description_streams.erase(type_full_name);
      for (auto& live_obj : live_objects) {
        if (live_obj.status != live_script_object::LIVE || live_obj.object == nullptr) {
          continue;
        }

        script_object* parent = live_obj.object;
        if (parent->dotnet_object == nullptr) {
          continue;
        }

        for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
          const script_object::behavior_handle& handle = parent->behavior_handles[i];
          const std::string_view name = split_behavior_name(handle.type_name).name;
          if (handle.instance == nullptr || handle.language != behavior_language::DOTNET || (name != type_class_name && name != type_full_name)) {
            continue;
          }
          /// one written with its language is kept under that name
          descriptions.erase(handle.type_name);
          description_streams.erase(handle.type_name);

          CORE_LOG_DEBUG(" - invalidating behavior '{}' on object '{}' due to matching .NET type ID {}", handle.type_name, parent->name, dotnet_type_id);
          retire_behavior(parent, i);
        }
      }
    }

    for (auto& live_obj : live_objects) {
      if (live_obj.status == live_script_object::LIVE && live_obj.object != nullptr) {
        script_object* obj = live_obj.object;
        if (obj->dotnet_object == nullptr || obj->dotnet_object->dn_type == nullptr) {
          continue;
        }

        if (obj->dotnet_object->dn_type->dotnet_id == dotnet_type_id) {
          CORE_LOG_DEBUG(" - invalidating script object [{}:{}] with ID {} due to matching .NET type ID {}", obj->name, obj->id, obj->id, dotnet_type_id);
          detach_dotnet_object(obj->id);
        }
      }
    }
  }

  void scripting_environment::reattach_invalidated_dotnet_behaviors() {
    PROFILE_SECTION("scripting_environment::reattach_invalidated_dotnet_behaviors");

    /// every instance is made before any is given its fields, since a field may hold
    ///  another object's behavior; and each has its fields before it is told it is awake
    struct remade_behavior {
      integer_t parent_id = -1;
      std::string type_name;
    };
    ostd::vector<remade_behavior> remade = {};
    for (auto& live_obj : live_objects) {
      if (live_obj.status != live_script_object::LIVE || live_obj.object == nullptr) {
        continue;
      }

      script_object* parent = live_obj.object;
      if (parent->dotnet_object == nullptr) {
        continue;
      }

      for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
        if (parent->behavior_handles[i].instance != nullptr) {
          continue;
        }

        CORE_LOG_DEBUG("[script {}] reattaching behavior '{}' to object '{}'", parent->id, parent->behavior_handles[i].type_name, parent->name);
        /// failure leaves the handle without an instance so the next assembly refresh retries
        ///  it (e.g. the behavior class was removed from this build of the assembly)
        if (instantiate_behavior(parent, parent->behavior_handles[i])) {
          remade.push_back({ .parent_id = parent->id, .type_name = parent->behavior_handles[i].type_name });
        }
      }
    }

    for (const remade_behavior& made : remade) {
      script_object* parent = get_object(made.parent_id);
      const auto found = std::ranges::find(parent->behavior_handles, made.type_name, &script_object::behavior_handle::type_name);
      if (found != parent->behavior_handles.end() && found->instance != nullptr) {
        apply_fields(*found, found->fields, nullptr);
        if (found->in_both) {
          found->given = found->fields;
        }
        found->fields.clear();
      }
    }

    for (const remade_behavior& made : remade) {
      if (live_objects[made.parent_id].status != live_script_object::LIVE) {
        continue;
      }
      script_object* parent = get_object(made.parent_id);
      const auto found = std::ranges::find(parent->behavior_handles, made.type_name, &script_object::behavior_handle::type_name);
      if (found != parent->behavior_handles.end()) {
        wake_behavior(parent, static_cast<size_t>(found - parent->behavior_handles.begin()));
      }
    }
  }

  void scripting_environment::retire_behaviors_of(behavior_language language) {
    PROFILE_SECTION("scripting_environment::retire_behaviors_of");
    for (auto& live_obj : live_objects) {
      if (live_obj.status != live_script_object::LIVE || live_obj.object == nullptr) {
        continue;
      }

      script_object* parent = live_obj.object;
      for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
        script_object::behavior_handle& handle = parent->behavior_handles[i];
        if (handle.instance == nullptr || handle.language != language) {
          continue;
        }
        /// the next ones made may have other fields
        descriptions.erase(handle.type_name);
        description_streams.erase(handle.type_name);
        handle.fields = capture_fields(handle);
        retire_behavior(parent, i);
      }
    }
  }

  size_t scripting_environment::rename_behaviors(const std::string_view from, const std::string_view to) {
    PROFILE_SECTION("scripting_environment::rename_behaviors");
    size_t renamed = 0;
    for (auto& live_obj : live_objects) {
      if (live_obj.status != live_script_object::LIVE || live_obj.object == nullptr) {
        continue;
      }

      script_object* parent = live_obj.object;
      for (size_t i = 0; i < parent->behavior_handles.size(); ++i) {
        if (parent->behavior_handles[i].type_name != from) {
          continue;
        }
        if (parent->behavior_handles[i].instance != nullptr) {
          /// said to be the other language's: the one that was made knew none of its fields
          script_object::behavior_handle& handle = parent->behavior_handles[i];
          const bool to_other = split_behavior_name(to).language.value_or(handle.language) != handle.language;
          handle.fields = to_other && !handle.given.empty() ? handle.given : capture_fields(handle);
          handle.given.clear();
          retire_behavior(parent, i);
        }
        if (i < parent->behavior_handles.size() && parent->behavior_handles[i].type_name == from) {
          parent->behavior_handles[i].type_name = std::string{ to };
          ++renamed;
        }
      }
    }
    if (renamed > 0) {
      descriptions.erase(std::string{ from });
      description_streams.erase(std::string{ from });
      reattach_invalidated_dotnet_behaviors();
    }
    return renamed;
  }

  void scripting_environment::choose_script_type(const std::string_view name, const std::string_view assembly) {
    PROFILE_SECTION("scripting_environment::choose_script_type");
    type_cache* types = dotnet.get_type_cache();
    if (types->choice_of(name) == assembly) {
      return;
    }

    const dotnet_type* before = types->get_type(name);
    const int32_t before_id = before != nullptr ? before->dotnet_id : -1;
    types->set_choice(name, assembly);
    const dotnet_type* meant = types->get_type(name);
    if (before == nullptr || meant == before) {
      return;
    }

    /// as when the assembly of the type that was meant is unloaded, but the type stays:
    ///  what was made from it is retired by its name, and made again from the other
    CORE_LOG_INFO("The type '{}' is now the one in '{}': what was made from the other is made again.", name, meant->owner != nullptr ? meant->owner->get_name() : std::string{ "no loaded assembly" });
    keep_dotnet_behavior_fields(before_id);
    invalidate_dotnet_script_objects_of_type(before_id);
    reattach_invalidated_dotnet_behaviors();
  }

  void scripting_environment::set_script_type_choices(std::span<const std::pair<std::string, std::string>> answers) {
    PROFILE_SECTION("scripting_environment::set_script_type_choices");
    /// names that had an answer and have none now, first: taken as a copy, since each is erased
    ostd::vector<std::string> unsaid;
    for (const auto& [name, assembly] : dotnet.get_type_cache()->choices()) {
      if (!std::ranges::contains(answers, name, &std::pair<std::string, std::string>::first)) {
        unsaid.push_back(name);
      }
    }
    for (const std::string& name : unsaid) {
      choose_script_type(name, {});
    }
    for (const auto& [name, assembly] : answers) {
      choose_script_type(name, assembly);
    }
  }

  void scripting_environment::say_names_in_both() {
    PROFILE_SECTION("scripting_environment::say_names_in_both");
    const behavior_maker* lua_maker = get_behavior_maker(behavior_language::LUA);
    if (lua_maker == nullptr || lua_maker->has == nullptr) {
      return;
    }
    for (const auto& live_obj : live_objects) {
      if (live_obj.status != live_script_object::LIVE || live_obj.object == nullptr) {
        continue;
      }
      for (script_object::behavior_handle& handle : live_obj.object->behavior_handles) {
        const behavior_name named = split_behavior_name(handle.type_name);
        if (named.language.has_value() || handle.language != behavior_language::DOTNET || handle.instance == nullptr) {
          continue;
        }
        const std::string name{ named.name };
        handle.in_both = lua_maker->has(name.c_str());
        if (!handle.in_both) {
          handle.given.clear();
        } else if (names_said.insert(name).second) {
          CORE_LOG_WARN("The behavior '{}' on '{}' is written in both C# and Lua, and C#'s is the one used. Write it as 'lua:{}' or 'C#:{}' to say which.", name, live_obj.object->name, name, name);
        }
      }
    }
  }

  void scripting_environment::detach_dotnet_object(integer_t id) {
    PROFILE_SECTION("scripting_environment::detach_dotnet_object");
    script_object* obj = get_object(id);
    OTHER_ASSERT(obj != nullptr, "Script object with ID {} does not exist.", id);

    if (obj->dotnet_object == nullptr) {
      CORE_LOG_ERROR("Script object with ID {} does not have a .NET object attached.", id);
      return;
    }

    CORE_LOG_DEBUG("[script {}] destroying .NET object [{}]", id, obj->name);

    /// behaviors were never attached to the NativeObjectManager; detaching them
    ///  there would throw C#-side
    if (obj->dotnet_native_registered) {
      dotnet_unregister_native_object(id);
    }
    /// a script may still hold the object: it is told the engine knows it as none
    if (const behavior_runtime* runtime = get_behavior_runtime(); runtime != nullptr) {
      runtime->bind_object(obj->dotnet_object->managed_object, -1);
    }
    dotnet.destroy_managed_object(obj->dotnet_object);
    obj->dotnet_object = nullptr;
  }

  lua_script* scripting_environment::load_lua_file(const std::string_view file_path) {
    return lua.load_file(file_path);
  }

}  // namespace other