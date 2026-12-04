using System;
using OtherCsBindings;

namespace Other
{
  [NativeComponent("transform")]
  public class Transform : Component
  {
    public Transform(ulong object_id)
      : base(object_id)
    {
    }

    [NativeFunction("TransformGetWorldPosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeGetWorldPosition;
    [NativeFunction("TransformSetWorldPosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeSetWorldPosition;
    [NativeFunction("TransformGetWorldRotation")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeGetWorldRotation;
    [NativeFunction("TransformSetWorldRotation")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, float, void> NativeSetWorldRotation;
    [NativeFunction("TransformGetWorldScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeGetWorldScale;
    [NativeFunction("TransformGetAxis")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, float*, void> NativeGetAxis;
    [NativeFunction("TransformCarry")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, float, float, float, float*, void> NativeCarry;
    [NativeFunction("TransformLookAt")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, float, float, float, void> NativeLookAt;
    [NativeFunction("TransformMove")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeMove;
    [NativeFunction("TransformTurn")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, float, void> NativeTurn;

    private Vec3 Axis(int which)
    {
      unsafe
      {
        float* v = stackalloc float[3];
        NativeGetAxis(ObjectId, which, v);
        return new Vec3(v[0], v[1], v[2]);
      }
    }

    private Vec3 Carry(int what, Vec3 value)
    {
      unsafe
      {
        float* v = stackalloc float[3];
        NativeCarry(ObjectId, what, value.X, value.Y, value.Z, v);
        return new Vec3(v[0], v[1], v[2]);
      }
    }

    /// its +Z, +X and +Y as its turn in the world leaves them, each of length one
    public Vec3 Forward => Axis(0);
    public Vec3 Right => Axis(1);
    public Vec3 Up => Axis(2);

    /// a point of its own into the world and back: placed, turned and sized
    public Vec3 TransformPoint(Vec3 point) => Carry(0, point);
    public Vec3 InverseTransformPoint(Vec3 point) => Carry(1, point);
    /// a direction is turned and nothing else: it keeps its length
    public Vec3 TransformDirection(Vec3 direction) => Carry(2, direction);
    public Vec3 InverseTransformDirection(Vec3 direction) => Carry(3, direction);

    /// turned where it stands so that its Forward is at the point
    public void LookAt(Vec3 target) => LookAt(target, Vec3.Up);
    public void LookAt(Vec3 target, Vec3 up)
    {
      unsafe { NativeLookAt(ObjectId, target.X, target.Y, target.Z, up.X, up.Y, up.Z); }
    }

    /// turned where it stands, about an axis of the world, by degrees
    public void Rotate(Vec3 axis, float degrees)
    {
      unsafe { NativeTurn(ObjectId, axis.X, axis.Y, axis.Z, degrees); }
    }

    /// moved in the world, whatever it is under. Translate moves it under its parent
    public void Move(Vec3 by)
    {
      unsafe { NativeMove(ObjectId, by.X, by.Y, by.Z); }
    }

    /// Position, Rotation and Scale are the object's own, under whatever it is under. the
    ///  three below are where that puts it in the world
    public Vec3 WorldPosition
    {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeGetWorldPosition(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
      set
      {
        unsafe { NativeSetWorldPosition(ObjectId, value.X, value.Y, value.Z); }
      }
    }

    public Quaternion WorldRotation
    {
      get
      {
        unsafe
        {
          float* q = stackalloc float[4];
          NativeGetWorldRotation(ObjectId, q);
          return new Quaternion(q[0], q[1], q[2], q[3]);
        }
      }
      set
      {
        unsafe { NativeSetWorldRotation(ObjectId, value.X, value.Y, value.Z, value.W); }
      }
    }

    /// read only: a scale set under a turned parent would not be a scale any more
    public Vec3 WorldScale
    {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeGetWorldScale(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
    }

    [NativeField("local_position")]
    public Vec3 Position { get => GetVec3(); set => SetVec3(value); }

    [NativeField("local_rotation_quat")]
    public Quaternion Rotation { get => GetQuat(); set => SetQuat(value); }

    [NativeField("local_scale")]
    public Vec3 Scale { get => GetVec3(); set => SetVec3(value); }

    /// the rotation in degrees round X (pitch), Y (yaw) and Z (roll), as the Inspector
    ///  shows it
    public Vec3 EulerAngles
    {
      get => Rotation.ToEulerAngles();
      set => Rotation = Quaternion.FromEuler(value);
    }

    public void Translate(Vec3 delta)
    {
      Position += delta;
    }
  }
}