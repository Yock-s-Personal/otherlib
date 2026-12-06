using System;
using System.Collections.Generic;
using Other;
using Other.Core;

/// the scene's physics as C# has it, for the suite to put beside what Lua and a program
///  were given. the scene it is asked in has unit boxes along +x that nothing moves: "Gate",
///  a trigger at 2, "Middle" at 4 and "Far" at 7 in the layer "red"; a "Crate" that floats
///  at 0 5 0, and a kinematic "Lift" at 0 10 0
public static class PhysicsProbe
{
  private static readonly string[] kNames = { "", "Gate", "Middle", "Far", "Crate", "Lift" };

  private static int IndexOf(SceneObject found)
  {
    return found == null ? 0 : Math.Max(Array.IndexOf(kNames, found.Name), 0);
  }

  private static PhysicsComponent Body(string name) => SceneObject.Find(name).GetComponent<PhysicsComponent>();

  /// the closest thing one line or shape meets. 0 a ray, 1 a ray that sees triggers, 2 a
  ///  ray that sees red alone, 3 a sphere, 4 a box turned an eighth about up, 5 a capsule
  private static bool Closest(int what, out RaycastHit hit)
  {
    Vec3 from = Vec3.Zero;
    Vec3 along = Vec3.UnitX;
    switch (what)
    {
      case 0: return Physics.Raycast(from, along, 20f, out hit);
      case 1: return Physics.Raycast(from, along, 20f, out hit, Physics.AllLayers, true);
      case 2: return Physics.Raycast(from, along, 20f, out hit, Physics.Mask("red"));
      case 3: return Physics.SphereCast(from, 0.25f, along, 20f, out hit);
      case 4: return Physics.BoxCast(from, new Vec3(0.25f, 0.25f, 0.25f), Quaternion.FromEuler(new Vec3(0f, 45f, 0f)), along, 20f, out hit);
      case 5: return Physics.CapsuleCast(from, 0.25f, 0.5f, Quaternion.Identity, along, 20f, out hit);
      default:
        hit = default;
        return false;
    }
  }

  /// one part of it: 0 whether there was one, 1 which object (its place in the names
  ///  above), 2 to 4 the point, 5 to 7 the normal, 8 how far
  public static float Cast(int what, int part)
  {
    bool found = Closest(what, out RaycastHit hit);
    return part switch
    {
      0 => found ? 1f : 0f,
      1 => IndexOf(hit.Object),
      2 => hit.Point.X,
      3 => hit.Point.Y,
      4 => hit.Point.Z,
      5 => hit.Normal.X,
      6 => hit.Normal.Y,
      7 => hit.Normal.Z,
      _ => hit.Distance,
    };
  }

  private static int Digits(IEnumerable<SceneObject> found)
  {
    int digits = 0;
    foreach (SceneObject one in found)
    {
      digits = digits * 10 + IndexOf(one);
    }
    return digits;
  }

  /// everything a line or a shape meets, triggers too, nearest first: each object's place
  ///  in the names as a digit. 0 a ray, 1 a sphere, 2 a box, 3 a capsule
  public static int CastAll(int what)
  {
    Vec3 from = Vec3.Zero;
    Vec3 along = Vec3.UnitX;
    RaycastHit[] hits = what switch
    {
      0 => Physics.RaycastAll(from, along, 20f, Physics.AllLayers, true),
      1 => Physics.SphereCastAll(from, 0.25f, along, 20f, Physics.AllLayers, true),
      2 => Physics.BoxCastAll(from, new Vec3(0.25f, 0.25f, 0.25f), Quaternion.Identity, along, 20f, Physics.AllLayers, true),
      _ => Physics.CapsuleCastAll(from, 0.25f, 0.5f, Quaternion.Identity, along, 20f, Physics.AllLayers, true),
    };
    List<SceneObject> objects = new();
    foreach (RaycastHit hit in hits)
    {
      objects.Add(hit.Object);
    }
    return Digits(objects);
  }

  /// what a shape is in, as digits. 0 a sphere over the two boxes, 1 the same seeing red
  ///  alone, 2 a plank over the two, 3 a capsule standing in the middle one, 4 a point in
  ///  it, 5 a point in the trigger that sees triggers
  public static int Overlap(int what)
  {
    Vec3 between = new Vec3(5.5f, 0f, 0f);
    IReadOnlyList<SceneObject> found = what switch
    {
      0 => Physics.OverlapSphere(between, 1.2f),
      1 => Physics.OverlapSphere(between, 1.2f, Physics.Mask("red")),
      2 => Physics.OverlapBox(between, new Vec3(1.2f, 0.1f, 0.1f), Quaternion.Identity),
      3 => Physics.OverlapCapsule(new Vec3(4f, 1f, 0f), 0.2f, 0.5f, Quaternion.Identity),
      4 => Physics.OverlapPoint(new Vec3(4.2f, 0.3f, -0.1f)),
      _ => Physics.OverlapPoint(new Vec3(2f, 0f, 0f), Physics.AllLayers, true),
    };
    return Digits(found);
  }

  /// 0 red, 1 the first layer and red, 2 a layer there is none of, 3 how many layers
  public static int Mask(int what)
  {
    return what switch
    {
      0 => (int)Physics.Mask("red"),
      1 => (int)Physics.Mask("default", "red"),
      2 => (int)Physics.Mask("nowhere"),
      _ => Physics.LayerNames.Length,
    };
  }

  public static float Gravity(int part)
  {
    Vec3 gravity = Physics.Gravity;
    return part switch { 0 => gravity.X, 1 => gravity.Y, _ => gravity.Z };
  }

  /// one thing done. 0 gravity set, 1 the crate's speed set, 2 its spin set, 3 a push, 4
  ///  a force, 5 a twist, 6 the crate put somewhere and stopped, 7 the same keeping its
  ///  speed, 8 the lift sent somewhere. 1 when it was done
  public static int Do(int what, float x, float y, float z)
  {
    Vec3 given = new Vec3(x, y, z);
    PhysicsComponent crate = Body("Crate");
    switch (what)
    {
      case 0: Physics.Gravity = given; return 1;
      case 1: crate.LinearVelocity = given; return 1;
      case 2: crate.AngularVelocity = given; return 1;
      case 3: crate.AddImpulse(given); return 1;
      case 4: crate.AddForce(given); return 1;
      case 5: crate.AddTorque(given); return 1;
      case 6: return crate.Teleport(given, SceneObject.Find("Crate").Transform.WorldRotation) ? 1 : 0;
      case 7: return crate.Teleport(given, SceneObject.Find("Crate").Transform.WorldRotation, true) ? 1 : 0;
      case 8:
      {
        PhysicsComponent lift = Body("Lift");
        return lift.MoveKinematic(given, SceneObject.Find("Lift").Transform.WorldRotation) ? 1 : 0;
      }
      default: return 0;
    }
  }

  /// one part of the crate's speed (0) or spin (1)
  public static float Speed(int what, int part)
  {
    PhysicsComponent crate = Body("Crate");
    Vec3 read = what == 0 ? crate.LinearVelocity : crate.AngularVelocity;
    return part switch { 0 => read.X, 1 => read.Y, _ => read.Z };
  }

  /// a setting of the crate's body given a value and read back. 0 friction, 1
  ///  restitution, 2 and 3 the dampings, 4 the gravity factor, 5 continuous detection, 6
  ///  its layers, 7 whether its table is its own, 8 that table
  public static float Setting(int what, float value)
  {
    PhysicsComponent crate = Body("Crate");
    switch (what)
    {
      case 0: crate.Friction = value; return crate.Friction;
      case 1: crate.Restitution = value; return crate.Restitution;
      case 2: crate.LinearDamping = value; return crate.LinearDamping;
      case 3: crate.AngularDamping = value; return crate.AngularDamping;
      case 4: crate.GravityFactor = value; return crate.GravityFactor;
      case 5: crate.ContinuousDetection = value != 0f; return crate.ContinuousDetection ? 1f : 0f;
      case 6: crate.Layers = (uint)value; return crate.Layers;
      case 7: crate.OwnCollidesWith = value != 0f; return crate.OwnCollidesWith ? 1f : 0f;
      case 8: crate.CollidesWith = (uint)value; return crate.CollidesWith;
      default: return float.NaN;
    }
  }

  /// the crate's collider given a value and read back. 0 what it is, 1 its radius, 2 its
  ///  half height, 3 whether a box is fitted to the model, 4 its half extents: the value,
  ///  twice it and three times it, of which the second is read
  public static float Collider(int what, float value)
  {
    PhysicsComponent crate = Body("Crate");
    switch (what)
    {
      case 0: crate.Shape = (PhysicsShapeKind)(uint)value; return (float)(uint)crate.Shape;
      case 1: crate.Radius = value; return crate.Radius;
      case 2: crate.HalfHeight = value; return crate.HalfHeight;
      case 3: crate.FitRenderBounds = value != 0f; return crate.FitRenderBounds ? 1f : 0f;
      case 4: crate.HalfExtents = new Vec3(value, value * 2f, value * 3f); return crate.HalfExtents.Y;
      default: return float.NaN;
    }
  }

  /// the "Load"'s weld: 0 the force on it, 1 whether it has broken, 2 what it breaks at,
  ///  3 whether it holds to the "Anchor"
  public static float Joint(int what)
  {
    JointComponent weld = SceneObject.Find("Load").GetComponent<JointComponent>();
    return what switch
    {
      0 => weld.Force,
      1 => weld.Broken ? 1f : 0f,
      2 => weld.BreakForce,
      _ => weld.Target == "Anchor" ? 1f : 0f,
    };
  }
}
