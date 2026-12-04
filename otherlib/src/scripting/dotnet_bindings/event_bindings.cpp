/**
 * \file scripting/dotnet_bindings/event_bindings.cpp
 **/
#include "scripting/dotnet_bindings/event_bindings.hpp"

#include <mutex>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "event/event_system.hpp"
#include "thread/thread_safety.hpp"

#include "script/scripting_environment.hpp"

#include "driver/driver.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"

namespace other {
  namespace bindings {

    namespace {

      struct subscription {
        event_system* events = nullptr;
        natural_t event_id = 0;
        event_system::listener_id listener = 0;
      };

      struct queued_event {
        natural_t subscription = 0;
        value data;
      };

      struct bridge_state {
        event_system* events_override = nullptr;
        /// main thread only
        ostd::unordered_map<natural_t, subscription> subscriptions;
        natural_t next_subscription = 1;

        std::mutex queue_mutex;
        ostd::vector<queued_event> queue;
      };

      bridge_state& bridge() {
        static bridge_state state;
        return state;
      }

      event_system* events() {
        if (bridge().events_override != nullptr) {
          return bridge().events_override;
        }
        driver* d = detail::get_dotnet_native_driver_unchecked();
        return d != nullptr ? d->get_event_system().get() : nullptr;
      }

      /// one call into the script side: the subscription, what its data is, and the bytes
      void dispatch(natural_t subscription_id, script_value_kind kind, const void* data, int32_t count) {
        if (subsystem<scripting_environment>::inert) {
          return;
        }
        auto* env = subsystem<scripting_environment>::get();
        if (env == nullptr) {
          return;
        }
        env->call_static_dotnet_method<int32_t>("Other.Core.Events", "Dispatch", subscription_id, static_cast<int32_t>(kind), data, count);
      }

      void deliver(natural_t subscription_id, const value& data) {
        PROFILE_SECTION("bindings::deliver-script-event");
        script_values::give(data, [subscription_id](const script_value_kind kind, const void* bytes, const int32_t count) { dispatch(subscription_id, kind, bytes, count); });
      }

      /// scripts are called from the main thread only. an event raised on another is kept,
      ///  with a copy of its data, until the main thread asks for what is waiting
      void on_event(natural_t subscription_id, const value& data) {
        if (is_on_main_thread()) {
          deliver(subscription_id, data);
          return;
        }
        std::scoped_lock lock(bridge().queue_mutex);
        bridge().queue.push_back({ .subscription = subscription_id, .data = data });
      }

    }  // namespace

    void native_event_register(const char* event_name) {
      if (event_system* ev = events(); ev != nullptr) {
        ev->register_event(event_name);
      }
    }

    void native_event_trigger(const char* event_name) {
      if (event_system* ev = events(); ev != nullptr) {
        ev->trigger_event(event_name);
      }
    }

    void native_event_trigger_with_string(const char* event_name, const char* data) {
      if (event_system* ev = events(); ev != nullptr) {
        ev->trigger_event(event_name, std::string{ data });
      }
    }

    void native_event_trigger_with_value(const char* event_name, const int32_t kind, const void* data, const int32_t count) {
      event_system* ev = events();
      if (ev == nullptr) {
        return;
      }
      const script_value_kind what = static_cast<script_value_kind>(kind);
      if (what == script_value_kind::NONE || (data == nullptr && what != script_value_kind::NAMED)) {
        ev->trigger_event(event_name);
        return;
      }
      /// an event nobody has listened to has nobody to carry the value to
      if (ev->has_event(event_name)) {
        ev->trigger_event(event_name, script_values::take(what, data, count));
      }
    }

    natural_t native_event_subscribe(const char* event_name) {
      event_system* ev = events();
      if (ev == nullptr) {
        return 0;
      }

      const natural_t event_id = ev->register_event(event_name);
      const natural_t subscription_id = bridge().next_subscription++;
      const event_system::listener_id listener = ev->add_listener(event_id, [subscription_id](const value& data) {
        on_event(subscription_id, data);
      });
      if (listener == 0) {
        return 0;
      }

      bridge().subscriptions[subscription_id] = { .events = ev, .event_id = event_id, .listener = listener };
      return subscription_id;
    }

    void native_event_unsubscribe(natural_t subscription_id) {
      auto it = bridge().subscriptions.find(subscription_id);
      if (it == bridge().subscriptions.end()) {
        return;
      }
      it->second.events->remove_listener(it->second.event_id, it->second.listener);
      bridge().subscriptions.erase(it);
    }

    void release_script_subscriptions() {
      for (const auto& [id, sub] : bridge().subscriptions) {
        sub.events->remove_listener(sub.event_id, sub.listener);
      }
      bridge().subscriptions.clear();

      std::scoped_lock lock(bridge().queue_mutex);
      bridge().queue.clear();
    }

    natural_t script_subscription_count() {
      return bridge().subscriptions.size();
    }

    void set_script_event_system(event_system* events) {
      release_script_subscriptions();
      bridge().events_override = events;
    }

    event_system* given_script_event_system() {
      return bridge().events_override;
    }

    void deliver_queued_script_events() {
      ostd::vector<queued_event> waiting;
      {
        std::scoped_lock lock(bridge().queue_mutex);
        waiting.swap(bridge().queue);
      }
      for (const queued_event& queued : waiting) {
        /// unsubscribed while it waited
        if (bridge().subscriptions.contains(queued.subscription)) {
          deliver(queued.subscription, queued.data);
        }
      }
    }

  }  // namespace bindings
}  // namespace other
