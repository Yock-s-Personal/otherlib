using OtherCsBindings;
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Threading.Tasks;

namespace Other.Core
{
#nullable enable
  /// what After and Every give: a call that waits, and the way to end it
  public sealed class TimerHandle
  {
    internal double left;
    internal double every;
    internal long order;
    internal bool repeats;
    internal bool unscaled;
    internal bool of_play;
    internal bool gone;
    internal Action? action;
    internal Assembly? owner;
    internal OtherBehavior? behavior;

    /// false once it was called for the last time or was cancelled
    public bool Active => !gone;

    public void Cancel()
    {
      gone = true;
      action = null;
      owner = null;
      behavior = null;
    }
  }

  /// what a coroutine yields to go on that many seconds later: of the scene's time, or of
  ///  the real one when it says unscaled
  public sealed class WaitForSeconds
  {
    public readonly float Seconds;
    public readonly bool Unscaled;

    public WaitForSeconds(float seconds, bool unscaled = false)
    {
      Seconds = seconds;
      Unscaled = unscaled;
    }
  }

  /// what StartCoroutine gives: a routine the engine steps once a frame
  public sealed class Coroutine
  {
    internal readonly Stack<IEnumerator> routines = new();
    internal double left;
    internal bool unscaled;
    internal AssetHold? hold;
    internal Coroutine? other;
    internal bool of_play;
    internal bool gone;
    internal Assembly? owner;
    internal OtherBehavior? behavior;

    /// false once it ran to its end, was stopped or threw
    public bool Running => !gone;

    public void Stop()
    {
      gone = true;
      routines.Clear();
      hold = null;
      other = null;
      owner = null;
      behavior = null;
    }
  }

  /// calls onto the main thread from any thread: the engine is called from that thread
  ///  and no other
  public static class MainThread
  {
    /// run by the engine on the main thread, at the top of the next frame
    public static void Post(Action action)
    {
      if (action == null)
      {
        return;
      }
      Timers.context.Post(static state => ((Action)state!)(), action);
    }

    /// whether the thread that asks is the one the engine calls scripts on
    public static bool IsCurrent => Timers.main_thread_id != 0 && Environment.CurrentManagedThreadId == Timers.main_thread_id;
  }

  /// waiting: a call after some seconds, a call every so often, and an await that comes
  ///  back on the main thread. the scene's time is what is counted, so a paused scene holds
  ///  its waits; one that says unscaled counts the real time. the play's end takes every
  ///  wait a play began
  public static class Timers
  {
    /// what an await comes back through: the engine runs it once a frame
    internal sealed class EngineContext : SynchronizationContext
    {
      private readonly Queue<(SendOrPostCallback call, object? state)> posted = new();
      private readonly List<(SendOrPostCallback call, object? state)> running = new();

      public override void Post(SendOrPostCallback d, object? state)
      {
        lock (posted)
        {
          posted.Enqueue((d, state));
        }
      }

      /// from the main thread it is the call itself: a wait for the pump would never end
      public override void Send(SendOrPostCallback d, object? state)
      {
        if (MainThread.IsCurrent)
        {
          d(state);
          return;
        }
        using var done = new ManualResetEventSlim(false);
        Post(_ =>
        {
          try
          {
            d(state);
          }
          finally
          {
            done.Set();
          }
        }, null);
        done.Wait();
      }

      public override SynchronizationContext CreateCopy()
      {
        return this;
      }

      /// what was posted before now. what one of them posts waits for the next frame
      internal void Run()
      {
        lock (posted)
        {
          while (posted.Count > 0)
          {
            running.Add(posted.Dequeue());
          }
        }
        foreach ((SendOrPostCallback call, object? state) in running)
        {
          try
          {
            call(state);
          }
          catch (Exception e)
          {
            Logger.LogError($"A call posted to the main thread threw: {e}");
          }
        }
        running.Clear();
      }

      internal int Drop(Assembly assembly)
      {
        lock (posted)
        {
          int before = posted.Count;
          for (int i = 0; i < before; i++)
          {
            (SendOrPostCallback call, object? state) = posted.Dequeue();
            if (!Belongs(call, assembly) && !Belongs(state, assembly))
            {
              posted.Enqueue((call, state));
            }
          }
          return before - posted.Count;
        }
      }
    }

    internal static readonly EngineContext context = new();
    internal static int main_thread_id;

    private static readonly List<TimerHandle> timers = new();
    private static readonly List<TimerHandle> due = new();
    private static readonly List<Coroutine> coroutines = new();
    private static long last_order;
    private static bool playing;
    private static bool watching_unloads;

    /// calls action once, that many seconds from now. a negative number of seconds is
    ///  refused, said in the log, and what comes back is not active
    public static TimerHandle After(float seconds, Action action, bool unscaled = false)
    {
      return Add(seconds, false, unscaled, action, null, OwnerOf(action));
    }

    /// calls action each time that many seconds pass, at most once a frame
    public static TimerHandle Every(float seconds, Action action, bool unscaled = false)
    {
      return Add(seconds, true, unscaled, action, null, OwnerOf(action));
    }

    /// done that many seconds from now. what awaits it on the main thread goes on there
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static Task Delay(float seconds, bool unscaled = false)
    {
      var done = new TaskCompletionSource();
      Add(seconds, false, unscaled, () => done.TrySetResult(), null, Assembly.GetCallingAssembly());
      return done.Task;
    }

    /// done at the top of the next frame
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static Task NextFrame()
    {
      var done = new TaskCompletionSource();
      Add(0f, false, true, () => done.TrySetResult(), null, Assembly.GetCallingAssembly());
      return done.Task;
    }

    /// how many timers and coroutines wait now
    public static int Waiting
    {
      get
      {
        int count = 0;
        foreach (TimerHandle timer in timers)
        {
          count += timer.gone ? 0 : 1;
        }
        foreach (Coroutine coroutine in coroutines)
        {
          count += coroutine.gone ? 0 : 1;
        }
        return count;
      }
    }

    internal static TimerHandle Add(float seconds, bool repeats, bool unscaled, Action? action, OtherBehavior? behavior, Assembly? owner)
    {
      var timer = new TimerHandle { left = seconds, every = seconds, repeats = repeats, unscaled = unscaled, action = action, behavior = behavior, owner = owner };
      if (action == null || !(seconds >= 0f) || float.IsInfinity(seconds))
      {
        Logger.LogError($"A timer was not begun: it needs a function to call and a number of seconds that is not negative, and was given {seconds}.");
        timer.Cancel();
        return timer;
      }
      Watch();
      timer.order = ++last_order;
      timer.of_play = playing;
      timers.Add(timer);
      return timer;
    }

    /// done once the asset is loaded or has failed: true when it is loaded
    internal static Task<bool> WhenHeld(AssetHold hold, Assembly owner)
    {
      if (hold.Loaded || hold.Failed)
      {
        return Task.FromResult(hold.Loaded);
      }
      var done = new TaskCompletionSource<bool>();
      TimerHandle? asked = null;
      asked = Add(0f, true, true, () =>
      {
        if (hold.Loaded || hold.Failed)
        {
          asked!.Cancel();
          done.TrySetResult(hold.Loaded);
        }
      }, null, owner);
      return done.Task;
    }

    /// run as far as its first yield, and then stepped once a frame
    internal static Coroutine Start(IEnumerator routine, OtherBehavior? behavior)
    {
      var coroutine = new Coroutine { behavior = behavior, of_play = playing };
      if (routine == null)
      {
        Logger.LogError("A coroutine was not begun: StartCoroutine was given nothing to run.");
        coroutine.gone = true;
        return coroutine;
      }
      Watch();
      coroutine.owner = routine.GetType().Assembly;
      coroutine.routines.Push(routine);
      coroutines.Add(coroutine);
      Step(coroutine);
      return coroutine;
    }

    /// a behaviour that is switched off or goes takes what it began with it
    internal static void StopOf(OtherBehavior behavior)
    {
      foreach (TimerHandle timer in timers)
      {
        if (timer.behavior == behavior)
        {
          timer.Cancel();
        }
      }
      foreach (Coroutine coroutine in coroutines)
      {
        if (coroutine.behavior == behavior)
        {
          coroutine.Stop();
        }
      }
    }

    internal static void StopCoroutinesOf(OtherBehavior behavior)
    {
      foreach (Coroutine coroutine in coroutines)
      {
        if (coroutine.behavior == behavior)
        {
          coroutine.Stop();
        }
      }
    }

    /// called by the engine, by name, at the top of each frame: what was posted, then the
    ///  timers that are due, the longest overdue first, then each coroutine a step
    internal static int Pump(double scene_delta, double real_delta, int now_playing)
    {
      playing = now_playing != 0;
      if (SynchronizationContext.Current != context)
      {
        SynchronizationContext.SetSynchronizationContext(context);
        main_thread_id = Environment.CurrentManagedThreadId;
      }
      context.Run();

      due.Clear();
      /// by count: what a call begins is not looked at before the next frame
      int timer_count = timers.Count;
      for (int i = 0; i < timer_count; i++)
      {
        TimerHandle timer = timers[i];
        if (timer.gone)
        {
          continue;
        }
        timer.left -= timer.unscaled ? real_delta : scene_delta;
        if (timer.left <= 0.0)
        {
          due.Add(timer);
        }
      }
      due.Sort(static (a, b) => a.left != b.left ? a.left.CompareTo(b.left) : a.order.CompareTo(b.order));
      foreach (TimerHandle timer in due)
      {
        Action? action = timer.action;
        if (timer.gone || action == null)
        {
          continue;
        }
        if (timer.repeats)
        {
          /// once a frame at most: a frame longer than the wait does not call it twice
          timer.left = Math.Max(timer.left + timer.every, 0.0);
        }
        else
        {
          timer.Cancel();
        }
        try
        {
          action();
        }
        catch (Exception e)
        {
          Logger.LogError($"A timer's function threw, and the timer is ended: {e}");
          timer.Cancel();
        }
      }
      due.Clear();

      int coroutine_count = coroutines.Count;
      for (int i = 0; i < coroutine_count; i++)
      {
        Coroutine coroutine = coroutines[i];
        if (coroutine.gone || !Ready(coroutine, scene_delta, real_delta))
        {
          continue;
        }
        Step(coroutine);
      }

      timers.RemoveAll(static timer => timer.gone);
      coroutines.RemoveAll(static coroutine => coroutine.gone);
      return 1;
    }

    /// called by the engine, by name, as a play begins and as it ends
    internal static int BeginPlay()
    {
      playing = true;
      return 1;
    }

    internal static int EndPlay()
    {
      playing = false;
      foreach (TimerHandle timer in timers)
      {
        if (timer.of_play)
        {
          timer.Cancel();
        }
      }
      foreach (Coroutine coroutine in coroutines)
      {
        if (coroutine.of_play)
        {
          coroutine.Stop();
        }
      }
      return 1;
    }

    /// whether what the coroutine waits for is over
    private static bool Ready(Coroutine coroutine, double scene_delta, double real_delta)
    {
      if (coroutine.left > 0.0)
      {
        coroutine.left -= coroutine.unscaled ? real_delta : scene_delta;
        return coroutine.left <= 0.0;
      }
      if (coroutine.hold != null)
      {
        if (!coroutine.hold.Loaded && !coroutine.hold.Failed)
        {
          return false;
        }
        coroutine.hold = null;
      }
      if (coroutine.other != null)
      {
        if (!coroutine.other.gone)
        {
          return false;
        }
        coroutine.other = null;
      }
      return true;
    }

    /// runs the routine as far as its next yield. null is the next frame, and so is
    ///  anything that is not one of what a coroutine waits for
    private static void Step(Coroutine coroutine)
    {
      try
      {
        while (coroutine.routines.Count > 0)
        {
          IEnumerator routine = coroutine.routines.Peek();
          if (!routine.MoveNext())
          {
            /// one that was run inside another: the outer goes on in the same frame
            if (coroutine.routines.Count > 0)
            {
              coroutine.routines.Pop();
            }
            continue;
          }

          switch (routine.Current)
          {
            case WaitForSeconds wait:
              coroutine.left = wait.Seconds;
              coroutine.unscaled = wait.Unscaled;
              return;
            case AssetHold hold:
              coroutine.hold = hold;
              return;
            case Coroutine other:
              coroutine.other = other;
              return;
            case IEnumerator inner:
              coroutine.routines.Push(inner);
              break;
            default:
              return;
          }
        }
        coroutine.gone = true;
      }
      catch (Exception e)
      {
        Logger.LogError($"A coroutine threw, and is stopped: {e}");
        coroutine.Stop();
      }
    }

    private static void Watch()
    {
      if (!watching_unloads)
      {
        ScriptAssemblies.Unloading += DropWaitsOf;
        watching_unloads = true;
      }
    }

    internal static Assembly? OwnerOf(Delegate? called)
    {
      return called?.Method.DeclaringType?.Assembly;
    }

    /// whether a thing is code or data of an assembly: a delegate into it, an object of
    ///  one of its types, or of a generic type made with one, as an await's own box is
    private static bool Belongs(object? thing, Assembly assembly)
    {
      if (thing == null)
      {
        return false;
      }
      if (thing is Delegate called)
      {
        return called.Method.DeclaringType?.Assembly == assembly || Belongs(called.Target, assembly);
      }
      Type type = thing.GetType();
      if (type.Assembly == assembly)
      {
        return true;
      }
      foreach (Type argument in type.GenericTypeArguments)
      {
        if (argument.Assembly == assembly)
        {
          return true;
        }
      }
      return false;
    }

    /// what waits is code of the assembly it was written in: when that assembly goes its
    ///  waits go, or they would keep it in memory and call its old code
    private static void DropWaitsOf(Assembly assembly)
    {
      int dropped = 0;
      foreach (TimerHandle timer in timers)
      {
        if (!timer.gone && timer.owner == assembly)
        {
          timer.Cancel();
          dropped++;
        }
      }
      foreach (Coroutine coroutine in coroutines)
      {
        if (!coroutine.gone && coroutine.owner == assembly)
        {
          coroutine.Stop();
          dropped++;
        }
      }
      dropped += context.Drop(assembly);
      if (dropped > 0)
      {
        Logger.LogWarning($"{dropped} wait(s) of '{assembly.GetName().Name}' were dropped as it was unloaded: a timer, a coroutine or an await that waited in it does not go on.");
      }

      if (assembly == typeof(Timers).Assembly)
      {
        ScriptAssemblies.Unloading -= DropWaitsOf;
        watching_unloads = false;
      }
    }
  }
#nullable disable
}
