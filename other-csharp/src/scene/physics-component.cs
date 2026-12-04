using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  public enum PhysicsBodyType : uint
  {
    Static = 0,
    Kinematic = 1,
    Dynamic = 2,
  }

  [NativeComponent("physics_component")]
  public class PhysicsComponent : Component
  {
    [NativeFunction("GetPhysicsBodyType")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt32> NativeGetPhysicsBodyType;
    [NativeFunction("SetPhysicsBodyType")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt32, void> NativeSetPhysicsBodyType;
    [NativeFunction("GetPhysicsMass")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeGetPhysicsMass;
    [NativeFunction("SetPhysicsMass")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, void> NativeSetPhysicsMass;
    [NativeFunction("GetPhysicsIsTrigger")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt32> NativeGetPhysicsIsTrigger;
    [NativeFunction("SetPhysicsIsTrigger")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt32, void> NativeSetPhysicsIsTrigger;
    [NativeFunction("GetPhysicsLinearVelocity")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeGetPhysicsLinearVelocity;
    [NativeFunction("SetPhysicsLinearVelocity")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeSetPhysicsLinearVelocity;
    [NativeFunction("GetPhysicsAngularVelocity")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeGetPhysicsAngularVelocity;
    [NativeFunction("SetPhysicsAngularVelocity")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeSetPhysicsAngularVelocity;
    [NativeFunction("PhysicsAddForce")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativePhysicsAddForce;
    [NativeFunction("PhysicsAddImpulse")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativePhysicsAddImpulse;
    [NativeFunction("PhysicsAddTorque")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativePhysicsAddTorque;
    [NativeFunction("PhysicsTeleport")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, UInt32, UInt32> NativePhysicsTeleport;
    [NativeFunction("PhysicsMoveKinematic")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, UInt32> NativePhysicsMoveKinematic;

    public PhysicsComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// edits write the authored settings; the scene reconciles the live body on the next
    /// frame's revalidation pass
    public PhysicsBodyType BodyType {
      get
      {
        unsafe
        {
          return (PhysicsBodyType)NativeGetPhysicsBodyType(ObjectId);
        }
      }
      set
      {
        unsafe
        {
          NativeSetPhysicsBodyType(ObjectId, (UInt32)value);
        }
      }
    }

    public float Mass {
      get
      {
        unsafe
        {
          return NativeGetPhysicsMass(ObjectId);
        }
      }
      set
      {
        unsafe
        {
          NativeSetPhysicsMass(ObjectId, value);
        }
      }
    }

    public bool IsTrigger {
      get
      {
        unsafe
        {
          return NativeGetPhysicsIsTrigger(ObjectId) != 0;
        }
      }
      set
      {
        unsafe
        {
          NativeSetPhysicsIsTrigger(ObjectId, value ? 1u : 0u);
        }
      }
    }

    /// the rest of what a body is made with. each is set on the live body, which keeps
    ///  its speed; only another BodyType makes the body again
    [NativeField("settings.friction")]
    public float Friction { get => GetF32(); set => SetF32(value); }
    [NativeField("settings.restitution")]
    public float Restitution { get => GetF32(); set => SetF32(value); }
    [NativeField("settings.linear_damping")]
    public float LinearDamping { get => GetF32(); set => SetF32(value); }
    [NativeField("settings.angular_damping")]
    public float AngularDamping { get => GetF32(); set => SetF32(value); }
    /// how much of the scene's gravity pulls it: 0 floats
    [NativeField("settings.gravity_factor")]
    public float GravityFactor { get => GetF32(); set => SetF32(value); }
    /// for what moves fast enough to pass through a wall between two steps
    [NativeField("settings.continuous_cd")]
    public bool ContinuousDetection { get => GetBool(); set => SetBool(value); }
    /// the layers it is in, as Physics.Mask gives them
    [NativeField("settings.layers")]
    public uint Layers { get => GetU32(); set => SetU32(value); }
    /// on: it collides with CollidesWith, in the place of what its layers collide with
    [NativeField("settings.own_collides_with")]
    public bool OwnCollidesWith { get => GetBool(); set => SetBool(value); }
    [NativeField("settings.collides_with")]
    public uint CollidesWith { get => GetU32(); set => SetU32(value); }

    /// the object and its body put at a place in the world, the body woken. it is stopped
    ///  unless it is to keep its speed. false for an object whose body is not there yet
    public bool Teleport(Vec3 position, Quaternion rotation, bool keep_velocity = false)
    {
      unsafe
      {
        float* pose = stackalloc float[7] { position.X, position.Y, position.Z, rotation.X, rotation.Y, rotation.Z, rotation.W };
        return NativePhysicsTeleport(ObjectId, pose, keep_velocity ? 1u : 0u) != 0;
      }
    }

    /// where a kinematic body is to be at the end of the next step: it sweeps there, and
    ///  pushes what is in the way. false for a body of another type
    public bool MoveKinematic(Vec3 position, Quaternion rotation)
    {
      unsafe
      {
        float* pose = stackalloc float[7] { position.X, position.Y, position.Z, rotation.X, rotation.Y, rotation.Z, rotation.W };
        return NativePhysicsMoveKinematic(ObjectId, pose) != 0;
      }
    }

    /// runtime verbs against the live body; forces accumulate over the next fixed step,
    /// impulses change velocity immediately. non-dynamic bodies warn and ignore
    public Vec3 LinearVelocity {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeGetPhysicsLinearVelocity(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
      set
      {
        unsafe
        {
          NativeSetPhysicsLinearVelocity(ObjectId, value.X, value.Y, value.Z);
        }
      }
    }

    public Vec3 AngularVelocity {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeGetPhysicsAngularVelocity(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
      set
      {
        unsafe
        {
          NativeSetPhysicsAngularVelocity(ObjectId, value.X, value.Y, value.Z);
        }
      }
    }

    public void AddForce(Vec3 force)
    {
      unsafe
      {
        NativePhysicsAddForce(ObjectId, force.X, force.Y, force.Z);
      }
    }

    public void AddImpulse(Vec3 impulse)
    {
      unsafe
      {
        NativePhysicsAddImpulse(ObjectId, impulse.X, impulse.Y, impulse.Z);
      }
    }

    public void AddTorque(Vec3 torque)
    {
      unsafe
      {
        NativePhysicsAddTorque(ObjectId, torque.X, torque.Y, torque.Z);
      }
    }
  }
#nullable disable
}
