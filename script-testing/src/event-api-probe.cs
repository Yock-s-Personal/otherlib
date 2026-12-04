using System;
using System.Collections.Generic;
using System.Globalization;
using Other;
using Other.Core;

/// what a hit is told with: a struct an event and a message carry as values by name
public struct HitInfo
{
  public SceneObject who;
  public Vec3 where;
  public float damage;
  public string note;
  public int count;
  public bool hard;
}

/// a struct that holds another, which nothing carries
public struct WrappedHit
{
  public HitInfo inner;
}

/// takes each message the suite sends, and notes what it was sent with
class MessageTaker : SceneBehavior
{
  void Poke() { BehaviorProbe.Note("first poked"); }
  void Hurt(float amount) { BehaviorProbe.Note($"first hurt {EventApiProbe.F(amount)}"); }
  void Named(string name) { BehaviorProbe.Note($"first named {name}"); }
  void Moved(Vec3 to) { BehaviorProbe.Note($"first moved {EventApiProbe.Told(to)}"); }
  void Struck(HitInfo hit) { BehaviorProbe.Note($"first struck {EventApiProbe.Told(hit)}"); }
  void Meet(SceneObject who) { BehaviorProbe.Note($"first met {who.Name}"); }
  void Throws() { throw new InvalidOperationException("thrown by the probe"); }
}

/// takes a poke as the first does, and a hurt only when it is a whole number
class SecondTaker : SceneBehavior
{
  void Poke() { BehaviorProbe.Note("second poked"); }
  void Hurt(int amount) { BehaviorProbe.Note($"second hurt {amount}"); }
  void Throws() { BehaviorProbe.Note("second asked after the first threw"); }
}

/// events and messages as C# has them, for the suite to put beside what Lua and a program
///  were given. the scene it is asked in has a "Mark" with the two takers and a "Base"
///  with none
public static class EventApiProbe
{
  private static readonly List<Subscription> held = new();

  private static SceneObject Mark => SceneObject.Find("Mark");
  private static SceneObject Base => SceneObject.Find("Base");

  /// a number, a vector and a hit as the suite's own device writes them
  internal static string F(float v) { return v.ToString("F4", CultureInfo.InvariantCulture); }
  internal static string Told(Vec2 v) { return $"[{F(v.X)}, {F(v.Y)}]"; }
  internal static string Told(Vec3 v) { return $"[{F(v.X)}, {F(v.Y)}, {F(v.Z)}]"; }
  internal static string Told(Vec4 v) { return $"[{F(v.X)}, {F(v.Y)}, {F(v.Z)}, {F(v.W)}]"; }
  internal static string Told(Quaternion v) { return $"[{F(v.X)}, {F(v.Y)}, {F(v.Z)}, {F(v.W)}]"; }
  internal static string Told(HitInfo hit)
  {
    return $"{(hit.who == null ? "nobody" : hit.who.Name)} {Told(hit.where)} {F(hit.damage)} {hit.note ?? "none"} {hit.count} {(hit.hard ? "true" : "false")}";
  }

  private static HitInfo WholeHit()
  {
    return new HitInfo { who = Base, where = new Vec3(1f, 2f, 3f), damage = 2.5f, note = "door", count = 3, hard = true };
  }

  /// listens to each event the suite raises, and notes what each carried. how many it
  ///  listens to
  public static int Listen()
  {
    held.Add(Events.Subscribe<long>("probe.int", v => BehaviorProbe.Note(v.ToString(CultureInfo.InvariantCulture))));
    held.Add(Events.Subscribe<float>("probe.float", v => BehaviorProbe.Note(F(v))));
    held.Add(Events.Subscribe<bool>("probe.bool", v => BehaviorProbe.Note(v ? "true" : "false")));
    held.Add(Events.Subscribe<string>("probe.text", v => BehaviorProbe.Note(v)));
    held.Add(Events.Subscribe<Vec2>("probe.vec2", v => BehaviorProbe.Note(Told(v))));
    held.Add(Events.Subscribe<Vec3>("probe.vec3", v => BehaviorProbe.Note(Told(v))));
    held.Add(Events.Subscribe<Vec4>("probe.vec4", v => BehaviorProbe.Note(Told(v))));
    held.Add(Events.Subscribe<Quaternion>("probe.quat", v => BehaviorProbe.Note(Told(v))));
    held.Add(Events.Subscribe<SceneObject>("probe.object", v => BehaviorProbe.Note($"object {v.ObjectID}")));
    held.Add(Events.Subscribe<HitInfo>("probe.hit", v => BehaviorProbe.Note(Told(v))));
    held.Add(Events.Subscribe<HitInfo>("probe.partial", v => BehaviorProbe.Note(Told(v))));
    int listening = 0;
    foreach (Subscription one in held)
    {
      listening += one.Active ? 1 : 0;
    }
    return listening;
  }

  public static int Stop()
  {
    foreach (Subscription one in held)
    {
      one.Dispose();
    }
    held.Clear();
    return 0;
  }

  /// raises one of the suite's events with the value the suite expects of it
  public static int Raise(int what)
  {
    switch (what)
    {
      case 0: Events.Trigger("probe.int", 7); break;
      case 1: Events.Trigger("probe.float", 2.5f); break;
      case 2: Events.Trigger("probe.bool", true); break;
      case 3: Events.Trigger("probe.text", "door"); break;
      case 4: Events.Trigger("probe.vec2", new Vec2(1f, 2f)); break;
      case 5: Events.Trigger("probe.vec3", new Vec3(1f, 2f, 3f)); break;
      case 6: Events.Trigger("probe.vec4", new Vec4(1f, 2f, 3f, 4f)); break;
      case 7: Events.Trigger("probe.quat", Mark.Transform.WorldRotation); break;
      case 8: Events.Trigger("probe.object", Mark); break;
      case 9: Events.Trigger("probe.hit", WholeHit()); break;
      default: return 0;
    }
    return 1;
  }

  /// 1 when a struct that holds a struct was refused, to send and to listen for
  public static int WrappedIsRefused()
  {
    bool thrown = false;
    try
    {
      Events.Trigger("probe.hit", new WrappedHit());
    }
    catch (NotSupportedException)
    {
      thrown = true;
    }
    Subscription listening = Events.Subscribe<WrappedHit>("probe.hit", _ => { });
    bool refused = !listening.Active;
    listening.Dispose();
    return thrown && refused ? 1 : 0;
  }

  /// sends one of the suite's messages, and says how many took it
  public static int Send(int what)
  {
    return what switch
    {
      0 => Mark.SendMessage("Poke"),
      1 => Mark.SendMessage("Hurt", 2.5f),
      2 => Mark.SendMessage("Hurt", 3),
      3 => Mark.SendMessage("Named", "door"),
      4 => Mark.SendMessage("Moved", new Vec3(1f, 2f, 3f)),
      5 => Mark.SendMessage("Meet", Base),
      6 => Mark.SendMessage("Nothing"),
      7 => Base.SendMessage("Poke"),
      8 => Mark.SendMessage("Struck", WholeHit()),
      9 => Mark.SendMessage("Throws"),
      _ => -1,
    };
  }
}
