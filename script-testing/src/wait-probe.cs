using System;
using System.Collections;
using System.Threading;
using System.Threading.Tasks;
using Other;
using Other.Core;

/// a behaviour with a routine the suite steps a frame at a time
class WaitWalker : SceneBehavior
{
  public IEnumerator Steps()
  {
    WaitProbe.step = 1;
    yield return null;
    WaitProbe.step = 2;
    yield return new WaitForSeconds(1f);
    WaitProbe.step = 3;
    yield return Inner();
    WaitProbe.step = 5;
    yield return new WaitForSeconds(1f, unscaled: true);
    WaitProbe.step = 6;
  }

  private IEnumerator Inner()
  {
    WaitProbe.step = 4;
    yield return null;
  }

  public IEnumerator UntilLoaded(AssetHold hold)
  {
    yield return hold;
    WaitProbe.loaded_in_routine = hold.Loaded ? 1 : 2;
  }
}

/// waiting as C# has it, for the suite to put beside what Lua and a program were given.
///  a timer is kept in a slot, and counts each time it is called
public static class WaitProbe
{
  private const int kSlots = 8;
  private static readonly TimerHandle[] held = new TimerHandle[kSlots];
  private static readonly int[] counts = new int[kSlots];
  private static int order;
  private static int awaited;
  private static int awaited_on_main;
  private static int worked_off_main;
  private static int back;
  private static int posted;
  private static int loaded_in_await;
  private static Coroutine running;
  private static AssetHold walk;
  internal static int step;
  internal static int loaded_in_routine;

  private static WaitWalker Walker => SceneObject.Find("Walker").GetBehavior<WaitWalker>();

  public static int Reset()
  {
    for (int i = 0; i < kSlots; i++)
    {
      held[i]?.Cancel();
      held[i] = null;
      counts[i] = 0;
    }
    running?.Stop();
    running = null;
    walk?.Release();
    walk = null;
    order = awaited = awaited_on_main = worked_off_main = back = posted = loaded_in_await = step = loaded_in_routine = 0;
    return 1;
  }

  /// 1 when the timer is waiting. a slot's timer counts, and writes its slot as the next
  ///  digit of the order
  public static int Begin(int slot, float seconds, int repeats, int unscaled)
  {
    Action called = () =>
    {
      counts[slot]++;
      order = order * 10 + slot;
    };
    held[slot] = repeats != 0 ? Timers.Every(seconds, called, unscaled != 0) : Timers.After(seconds, called, unscaled != 0);
    return held[slot].Active ? 1 : 0;
  }

  public static int Cancel(int slot)
  {
    held[slot].Cancel();
    return held[slot].Active ? 1 : 0;
  }

  public static int Count(int slot) => counts[slot];
  public static int Active(int slot) => held[slot].Active ? 1 : 0;
  public static int Order() => order;
  public static int Waiting() => Timers.Waiting;

  public static async void AwaitDelay(float seconds)
  {
    await Timers.Delay(seconds);
    awaited++;
    awaited_on_main += MainThread.IsCurrent ? 1 : 0;
  }

  public static async void AwaitNextFrame()
  {
    await Timers.NextFrame();
    awaited++;
    awaited_on_main += MainThread.IsCurrent ? 1 : 0;
  }

  /// work on a thread of the pool, and then the rest of the method
  public static async void AwaitWork()
  {
    await Task.Run(() => { worked_off_main = MainThread.IsCurrent ? 2 : 1; });
    back = MainThread.IsCurrent ? 1 : 2;
  }

  public static int Awaited() => awaited;
  public static int AwaitedOnMain() => awaited_on_main;
  public static int WorkedOffMain() => worked_off_main;
  public static int Back() => back;

  /// posts from a thread of its own, which is over when this comes back. what was run
  ///  by then: nothing
  public static int PostFromThread()
  {
    var thread = new Thread(() => MainThread.Post(() => { posted = MainThread.IsCurrent ? 1 : 2; }));
    thread.Start();
    thread.Join();
    return posted;
  }

  public static int Posted() => posted;

  /// the walker's routine, and a timer of the walker's own in slot 7
  public static int StartSteps()
  {
    WaitWalker walker = Walker;
    running = walker.StartCoroutine(walker.Steps());
    held[7] = walker.Every(0.5f, () => { counts[7]++; });
    return step;
  }

  public static int Step() => step;
  public static int Running() => running != null && running.Running ? 1 : 0;
  public static int StopSteps()
  {
    Walker.StopCoroutine(running);
    return running.Running ? 1 : 0;
  }

  public static int Disable()
  {
    Walker.Enabled = false;
    return Walker.Enabled ? 1 : 0;
  }

  /// holds the suite's clip, and waits for it in a routine of the walker's and in an await
  public static int WaitForWalk()
  {
    walk = AssetHold.Load("heldassets://walk.oanim", AssetKind.Animation);
    if (walk == null)
    {
      return 0;
    }
    Walker.StartCoroutine(Walker.UntilLoaded(walk));
    AwaitWalk();
    return 1;
  }

  private static async void AwaitWalk()
  {
    bool loaded = await walk.WhenLoaded();
    loaded_in_await = loaded && MainThread.IsCurrent ? 1 : 2;
  }

  /// what Timers does as this assembly is unloaded, asked for without unloading it. how
  ///  many timers and coroutines wait after
  public static int DropOwn()
  {
    var drop = typeof(Timers).GetMethod("DropWaitsOf", System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Static);
    drop.Invoke(null, new object[] { typeof(WaitProbe).Assembly });
    return Timers.Waiting;
  }

  public static int LoadedInRoutine() => loaded_in_routine;
  public static int LoadedInAwait() => loaded_in_await;
}
