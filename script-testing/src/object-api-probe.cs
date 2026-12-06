using System;
using Other;
using Other.Core;

/// says what it is told with its object's name before it, and where its object is in the
///  world when it wakes
class NamedRecorder : SceneBehavior
{
  protected override void OnAwake()
  {
    Vec3 at = Transform.WorldPosition;
    BehaviorProbe.Note($"{SceneObject.Name} awake at {at.X:F0} {at.Y:F0} {at.Z:F0}");
  }

  protected override void OnEnable() { BehaviorProbe.Note($"{SceneObject.Name} enable"); }
  protected override void OnStart() { BehaviorProbe.Note($"{SceneObject.Name} start"); }
  protected override void OnUpdate() { BehaviorProbe.Note($"{SceneObject.Name} update"); }
  protected override void OnDisable() { BehaviorProbe.Note($"{SceneObject.Name} disable"); }
}

/// an object and its transform as C# has them, for the suite to put beside what Lua and a
///  program were given. the scene it is asked in has a "Base" with an "Arm" under it and a
///  "Tip" under that, and a "Mark" at the top; each has its name in small letters as a tag
public static class ObjectApiProbe
{
  public const string kCrate = "prefabs/crate.oprefab";

  private static SceneObject Base => SceneObject.Find("Base");
  private static SceneObject Arm => SceneObject.Find("Arm");
  private static SceneObject Tip => SceneObject.Find("Tip");
  private static SceneObject Mark => SceneObject.Find("Mark");

  /// one part of something read of the Tip. 0 its place, 1 its scale, 2 its forward, 3 its
  ///  right and 4 its up, in the world; 5 the point given carried into the world and 6 back,
  ///  7 the direction given carried into the world and 8 back
  public static float Read(int what, int part, float x, float y, float z)
  {
    Transform t = Tip.Transform;
    Vec3 given = new Vec3(x, y, z);
    Vec3 read = what switch
    {
      0 => t.WorldPosition,
      1 => t.WorldScale,
      2 => t.Forward,
      3 => t.Right,
      4 => t.Up,
      5 => t.TransformPoint(given),
      6 => t.InverseTransformPoint(given),
      7 => t.TransformDirection(given),
      8 => t.InverseTransformDirection(given),
      _ => new Vec3(float.NaN, float.NaN, float.NaN),
    };
    return part switch { 0 => read.X, 1 => read.Y, _ => read.Z };
  }

  /// one part of the Tip's turn in the world: x, y, z, then w
  public static float ReadTurn(int part)
  {
    Quaternion turn = Tip.Transform.WorldRotation;
    return part switch { 0 => turn.X, 1 => turn.Y, 2 => turn.Z, _ => turn.W };
  }

  /// the Tip placed or turned. 0 placed in the world, 1 given the Mark's turn, 2 turned to
  ///  look at the point, 3 the same with +x as up, 4 moved by, 5 turned about the axis
  public static int Write(int what, float x, float y, float z, float degrees)
  {
    Transform t = Tip.Transform;
    Vec3 given = new Vec3(x, y, z);
    switch (what)
    {
      case 0: t.WorldPosition = given; break;
      case 1: t.WorldRotation = Mark.Transform.WorldRotation; break;
      case 2: t.LookAt(given); break;
      case 3: t.LookAt(given, Vec3.UnitX); break;
      case 4: t.Move(given); break;
      case 5: t.Rotate(given, degrees); break;
      default: return 0;
    }
    return 1;
  }

  /// what is read of the objects, each against what the scene was made with. 1 when all
  ///  is so; anything else is the place of the first thing that was not
  public static int Reads()
  {
    SceneObject tip = Tip;
    SceneObject arm = Arm;
    if (tip == null || !tip.IsAlive || tip.Name != "Tip") { return 2; }
    if (!tip.HasTag("tip") || tip.HasTag("arm")) { return 3; }
    if (!ReferenceEquals(tip.Parent, arm) || !ReferenceEquals(arm.Parent, Base) || Base.Parent != null) { return 4; }
    if (arm.Children.Count != 1 || !ReferenceEquals(arm.Children[0], tip) || tip.Children.Count != 0) { return 5; }
    if (SceneObject.FindAllWithTag("tip").Count != 1 || !ReferenceEquals(SceneObject.FindWithTag("mark"), Mark)) { return 6; }
    if (SceneObject.FindAllWithTag("no-such-tag").Count != 0) { return 7; }
    if (!tip.Active || !tip.ActiveInScene || !tip.Visible) { return 8; }
    if (!tip.HasComponent<Transform>() || tip.HasComponent<GridComponent>()) { return 9; }
    return 1;
  }

  /// one thing done to the objects, each the thing a row of the 'object' device does
  public static int Do(int what)
  {
    SceneObject tip = Tip;
    switch (what)
    {
      case 0: tip.Name = "Point"; break;
      case 1: tip.AddTag("sharp"); break;
      case 2: tip.RemoveTag("tip"); break;
      case 3: tip.SetParent(Mark); break;
      case 4: tip.SetParent(null); break;
      case 5: Arm.Active = false; break;
      case 6: Arm.Visible = false; break;
      case 7: tip.AddComponent<GridComponent>(); break;
      case 8: tip.RemoveComponent<GridComponent>(); break;
      case 9: return tip.Duplicate() != null ? 1 : 0;
      case 10: Arm.Destroy(); break;
      case 11: return Scene.Instantiate(kCrate, new Vec3(4f, 5f, 6f), Mark.Transform.WorldRotation) != null ? 1 : 0;
      case 12: return Scene.Instantiate(kCrate, new Vec3(4f, 5f, 6f), Mark.Transform.WorldRotation, Base) != null ? 1 : 0;
      default: return 0;
    }
    return 1;
  }

  /// whether the crate's behaviour woke where the crate was asked for
  public static int CrateAwokeWhereItWasPut() { return BehaviorProbe.Noted("Crate awake at 4 5 6") ? 1 : 0; }

  /// one part of what the scene is cleared to
  public static float ClearColour(int part)
  {
    Color colour = Scene.ClearColor;
    return part switch { 0 => colour.R, 1 => colour.G, 2 => colour.B, _ => colour.A };
  }

  /// 1 when the scene says the colour it was given
  public static int SetClearColour(float r, float g, float b, float a)
  {
    Scene.ClearColor = new Color(r, g, b, a);
    return Scene.ClearColor == new Color(r, g, b, a) ? 1 : 0;
  }

  public static int Playing() => Scene.IsPlaying ? 1 : 0;

  /// the switch as C# reads it of the Tip: 1 for its own, 2 for it and all above it
  public static int Switch()
  {
    SceneObject tip = Tip;
    return (tip.Active ? 1 : 0) | (tip.ActiveInScene ? 2 : 0);
  }
}
