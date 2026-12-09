using System;
using OtherCsBindings;

namespace Other
{
  /// a place the scene is drawn six ways from, and the box in which what was drawn stands
  ///  in for the sky: its mirror image in what is shiny, and its light on what is not. it is
  ///  drawn when first seen and when it is moved, not as other things move: Capture()
  [NativeComponent("reflection_probe_component")]
  public class ReflectionProbeComponent : Component
  {
    public ReflectionProbeComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// how far across the box is each way. it stands about the object's place, square to
    ///  the world
    [NativeField("box_size")]
    public Vec3 BoxSize { get => GetVec3(); set => SetVec3(value); }
    /// how far inside the box's side the probe's light gives way to the sky's
    [NativeField("fade")]
    public float Fade { get => GetF32(); set => SetF32(value); }
    /// how strong the probe's light is
    [NativeField("intensity")]
    public float Intensity { get => GetF32(); set => SetF32(value); }
    /// how many times it was asked to be drawn again
    [NativeField("captures")]
    public uint Captures { get => GetU32(); set => SetU32(value); }

    /// has the scene drawn again from the probe's place, a face a frame from the next
    ///  frame on: after something it shows was moved, or a light it shows was changed
    public void Capture()
    {
      Captures = Captures + 1;
    }
  }
}
