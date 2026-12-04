using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  /// a weld of this object's body to another's, made when the scene plays. it holds until
  ///  the force on it goes over BreakForce
  [NativeComponent("physics_joint_component")]
  public class JointComponent : Component
  {
    [NativeFunction("PhysicsJointForce")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeJointForce;
    [NativeFunction("PhysicsJointBroken")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt32> NativeJointBroken;

    public JointComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// the name of the object it holds to
    [NativeField("target_object_name")]
    public string Target { get => GetNativeString(); set => SetNativeString(value); }
    /// the force that breaks it, in newtons. 0 never breaks
    [NativeField("break_force")]
    public float BreakForce { get => GetF32(); set => SetF32(value); }

    /// what it held through the last step, in newtons
    public float Force
    {
      get
      {
        unsafe
        {
          return NativeJointForce(ObjectId);
        }
      }
    }

    public bool Broken
    {
      get
      {
        unsafe
        {
          return NativeJointBroken(ObjectId) != 0;
        }
      }
    }
  }
#nullable disable
}
