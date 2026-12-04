using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;
using OtherCsBindings;
using Kind = Other.Core.ScriptValues.Kind;

namespace Other.Core
{
  /// one handler listening to one engine event. disposing it stops the listening; so does
  ///  unloading the assembly the handler lives in
  public sealed class Subscription : IDisposable
  {
    internal ulong id;

    internal Subscription(ulong id)
    {
      this.id = id;
    }

    public bool Active => id != 0;

    public void Dispose()
    {
      Events.Unsubscribe(this);
    }
  }

  public static class Events
  {
    [NativeFunction("EventRegister")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, void> NativeRegister;
    [NativeFunction("EventTrigger")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, void> NativeTrigger;
    [NativeFunction("EventTriggerWithString")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, void> NativeTriggerWithString;
    [NativeFunction("EventTriggerWithValue")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, void*, int, void> NativeTriggerWithValue;
    [NativeFunction("EventSubscribe")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, ulong> NativeSubscribe;
    [NativeFunction("EventUnsubscribe")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeUnsubscribe;

    private abstract class Listener
    {
      public string event_name = string.Empty;
      public Assembly? owner;
      /// a payload of a kind the handler did not ask for is reported once, not every time
      public bool refused;

      public abstract bool Deliver(Kind kind, IntPtr data, int count);
    }

    private sealed class PlainListener : Listener
    {
      public Action handler = () => { };

      public override bool Deliver(Kind kind, IntPtr data, int count)
      {
        handler();
        return true;
      }
    }

    private sealed class TypedListener<T> : Listener
    {
      public Action<T> handler = _ => { };

      public override bool Deliver(Kind kind, IntPtr data, int count)
      {
        if (!TryRead(kind, data, count, out T value))
        {
          return false;
        }
        handler(value);
        return true;
      }
    }

    private static readonly Dictionary<ulong, Listener> listeners = new();
    private static bool watching_unloads;

    public static void Register(string event_name)
    {
      unsafe
      {
        using var event_name_utf8 = new Utf8Arg(event_name, stackalloc byte[Utf8Arg.StackSize]);
        NativeRegister(event_name_utf8.Pointer);
      }
    }

    public static void Trigger(string event_name)
    {
      unsafe
      {
        using var event_name_utf8 = new Utf8Arg(event_name, stackalloc byte[Utf8Arg.StackSize]);
        NativeTrigger(event_name_utf8.Pointer);
      }
    }

    public static void Trigger(string event_name, string data)
    {
      unsafe
      {
        using var event_name_utf8 = new Utf8Arg(event_name, stackalloc byte[Utf8Arg.StackSize]);
        using var data_utf8 = new Utf8Arg(data, stackalloc byte[Utf8Arg.StackSize]);
        NativeTriggerWithString(event_name_utf8.Pointer, data_utf8.Pointer);
      }
    }

    /// data is one of: bool, int, uint, long, ulong, float, double, string, Vec2, Vec3, Vec4,
    ///  Quaternion, SceneObject, or a struct with public fields of those, which every
    ///  listener is given by the names of its fields. an object alone goes as its id
    public static void Trigger<T>(string event_name, T data)
    {
      unsafe
      {
        using var event_name_utf8 = new Utf8Arg(event_name, stackalloc byte[Utf8Arg.StackSize]);
        ScriptValues.Pack(data, out Kind kind, out void* bytes, out int count);
        NativeTriggerWithValue(event_name_utf8.Pointer, (int)kind, bytes, count);
      }
    }

    /// handler is called on the main thread each time the event is raised, whatever it carries
    public static Subscription Subscribe(string event_name, Action handler)
    {
      return Add(event_name, new PlainListener { handler = handler, owner = handler.Method.DeclaringType?.Assembly });
    }

    /// handler is called on the main thread with the event's data. T is one of: bool, int,
    ///  uint, long, ulong, float, double, string, Vec2, Vec3, Vec4, Quaternion, SceneObject,
    ///  or a struct with public fields of those. an integer is given to any integer type
    ///  it fits in and to a float; a struct is given each value sent under the name of one
    ///  of its fields. data of another kind is an error and the handler is not called
    public static Subscription Subscribe<T>(string event_name, Action<T> handler)
    {
      if (ScriptValues.WhyNot(typeof(T)) is string why)
      {
        Logger.LogError($"Could not subscribe to the event '{event_name}': {why}");
        return new Subscription(0);
      }
      return Add(event_name, new TypedListener<T> { handler = handler, owner = handler.Method.DeclaringType?.Assembly });
    }

    internal static void Unsubscribe(Subscription subscription)
    {
      if (subscription.id == 0)
      {
        return;
      }
      listeners.Remove(subscription.id);
      unsafe { NativeUnsubscribe(subscription.id); }
      subscription.id = 0;
    }

    private static Subscription Add(string event_name, Listener listener)
    {
      if (!watching_unloads)
      {
        ScriptAssemblies.Unloading += DropSubscriptionsOf;
        watching_unloads = true;
      }

      ulong id;
      unsafe
      {
        using var event_name_utf8 = new Utf8Arg(event_name, stackalloc byte[Utf8Arg.StackSize]);
        id = NativeSubscribe(event_name_utf8.Pointer);
      }
      if (id == 0)
      {
        Logger.LogError($"Could not subscribe to the event '{event_name}': there is no event system to listen on.");
        return new Subscription(0);
      }

      listener.event_name = event_name;
      listeners[id] = listener;
      return new Subscription(id);
    }

    /// a handler is code of the assembly it was written in: when that assembly goes, so do
    ///  its subscriptions, or they would keep it in memory and keep calling its old code
    private static void DropSubscriptionsOf(Assembly assembly)
    {
      var gone = new List<ulong>();
      foreach (var entry in listeners)
      {
        if (entry.Value.owner == assembly)
        {
          gone.Add(entry.Key);
        }
      }
      foreach (ulong id in gone)
      {
        listeners.Remove(id);
        unsafe { NativeUnsubscribe(id); }
      }

      if (assembly == typeof(Events).Assembly)
      {
        ScriptAssemblies.Unloading -= DropSubscriptionsOf;
        watching_unloads = false;
      }
    }

    /// called by the engine, by name, for each subscription an event reaches
    internal static int Dispatch(ulong subscription, int kind, IntPtr data, int count)
    {
      if (!listeners.TryGetValue(subscription, out Listener? listener))
      {
        return 0;
      }

      try
      {
        if (!listener.Deliver((Kind)kind, data, count) && !listener.refused)
        {
          listener.refused = true;
          Logger.LogError($"A handler subscribed to '{listener.event_name}' was not called: the event carries {(Kind)kind}, which its parameter cannot take.");
        }
      }
      catch (Exception e)
      {
        Logger.LogError($"A handler subscribed to '{listener.event_name}' threw: {e}");
      }
      return 1;
    }

    private static bool TryRead<T>(Kind kind, IntPtr data, int count, out T value)
    {
      if (ScriptValues.Read(kind, data, count, typeof(T), out object? read))
      {
        value = (T)read!;
        return true;
      }
      value = default!;
      return false;
    }
  }
}
