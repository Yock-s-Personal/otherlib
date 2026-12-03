using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  /// a thing that walks. while the scene plays it goes where it is asked by Move, stops at
  ///  what is in its way and slides along it, goes up a step and a slope it can, falls where
  ///  nothing holds it and knows what it stands on. it has a body, which it keeps kinematic
  ///  with a capsule that fits; its object's place is the middle of that capsule
  [NativeComponent("character_controller_component")]
  public class CharacterController : Component
  {
    [NativeFunction("CharacterMove")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeCharacterMove;
    [NativeFunction("CharacterLaunch")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeCharacterLaunch;
    [NativeFunction("CharacterState")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, float*, UInt64*, NativeBool32> NativeCharacterState;

    public CharacterController(ulong object_id)
      : base(object_id)
    {
    }

    /// from the bottom of its capsule to the top
    [NativeField("height")]
    public float Height { get => GetF32(); set => SetF32(value); }
    [NativeField("radius")]
    public float Radius { get => GetF32(); set => SetF32(value); }
    /// the highest thing it goes up as a step
    [NativeField("step_height")]
    public float StepHeight { get => GetF32(); set => SetF32(value); }
    /// the steepest ground it stands and walks on, in degrees from level
    [NativeField("slope_limit")]
    public float SlopeLimit { get => GetF32(); set => SetF32(value); }
    /// how far from what it meets it stays
    [NativeField("skin")]
    public float Skin { get => GetF32(); set => SetF32(value); }
    /// multiplies gravity for it. at 0 it does not fall, and a script moves it up and down
    [NativeField("gravity_factor")]
    public float GravityFactor { get => GetF32(); set => SetF32(value); }

    /// goes by that much at its next step, beside what falling does. to walk at a speed:
    ///  Move(direction * speed * Time.DeltaTime), every frame
    public void Move(Vec3 by)
    {
      unsafe
      {
        NativeCharacterMove(ObjectId, by.X, by.Y, by.Z);
      }
    }

    /// is thrown at that speed, which falling then bends: a jump is Launch(new Vec3(0, 5, 0)).
    ///  thrown from the ground with nothing to lift it, it is on the ground again at once
    public void Launch(Vec3 velocity)
    {
      unsafe
      {
        NativeCharacterLaunch(ObjectId, velocity.X, velocity.Y, velocity.Z);
      }
    }

    /// whether it stood on something after its last step
    public bool IsGrounded => State(out _, out _, out _);

    /// the object it stands on. null when it stands on nothing
    public SceneObject? Ground
    {
      get
      {
        State(out _, out _, out ulong under);
        return under != 0 ? SceneObject.FromId(under) : null;
      }
    }

    /// which way the ground under it faces. up, when it stands on nothing
    public Vec3 GroundNormal
    {
      get
      {
        State(out _, out Vec3 normal, out _);
        return normal;
      }
    }

    /// how fast it went over its last step, with what stopped it taken off
    public Vec3 Velocity
    {
      get
      {
        State(out Vec3 velocity, out _, out _);
        return velocity;
      }
    }

    private bool State(out Vec3 velocity, out Vec3 ground_normal, out ulong ground)
    {
      unsafe
      {
        float* went = stackalloc float[3];
        float* normal = stackalloc float[3];
        ulong under = 0;
        normal[1] = 1f;
        bool grounded = NativeCharacterState(ObjectId, went, normal, &under);
        velocity = new Vec3(went[0], went[1], went[2]);
        ground_normal = new Vec3(normal[0], normal[1], normal[2]);
        ground = under;
        return grounded;
      }
    }
  }
}
