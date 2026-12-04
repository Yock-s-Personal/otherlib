/**
 * \file scripting/dotnet_bindings/event_bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_EVENT_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_EVENT_BINDINGS_HPP

#include "core/defines.hpp"

#include "scripting/script_values.hpp"

namespace other {

  class event_system;

  namespace bindings {

    /// what an event's data is when it crosses to a script or comes from one
    using script_value_kind = script_values::kind;

    void native_event_register(const char* event_name);
    void native_event_trigger(const char* event_name);
    void native_event_trigger_with_string(const char* event_name, const char* data);
    /// data points at one value of the kind, and at count records for a list of named
    ///  values; NONE triggers with what the event last held
    void native_event_trigger_with_value(const char* event_name, int32_t kind, const void* data, int32_t count);

    /// registers the event if nobody has, and listens to it for a script. 0 when there is
    ///  no event system to listen on
    natural_t native_event_subscribe(const char* event_name);
    void native_event_unsubscribe(natural_t subscription);

    /// the event system scripts trigger and listen on, in place of the driver's. null goes
    ///  back to the driver's. taking either away takes every subscription back first
    void set_script_event_system(event_system* events);
    /// the one that was set in the driver's place, and null when none was
    event_system* given_script_event_system();
    void release_script_subscriptions();
    natural_t script_subscription_count();
    /// hands scripts the events that were raised on other threads since the last call
    void deliver_queued_script_events();

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_EVENT_BINDINGS_HPP