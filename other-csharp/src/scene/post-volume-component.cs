using System;
using OtherCsBindings;

namespace Other
{
  /// a box in which a camera has other values than the scene's: a Post Effects or a Fog
  ///  on the same object is for a camera in the box. it holds no values itself
  [NativeComponent("post_volume_component")]
  public class PostVolumeComponent : Component
  {
    public PostVolumeComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// how far across the box is each way, about the object's place and square to the world
    [NativeField("box_size")]
    public Vec3 BoxSize { get => GetVec3(); set => SetVec3(value); }
    /// how far inside the box's side the object's values are whole
    [NativeField("fade")]
    public float Fade { get => GetF32(); set => SetF32(value); }
    /// how much of the object's values a camera well inside the box has
    [NativeField("weight")]
    public float Weight { get => GetF32(); set => SetF32(value); }
    /// where a camera is in more than one box, the higher number wins
    [NativeField("priority")]
    public int Priority { get => GetI32(); set => SetI32(value); }
  }
}
