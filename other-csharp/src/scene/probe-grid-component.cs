using System;
using OtherCsBindings;

namespace Other
{
  /// a box cut into cells with a probe in the middle of each: a place inside the box takes
  ///  its light from all round from the probes about it, in the sky's stead. it is drawn
  ///  when first seen and when it is moved, not as other things move: Capture()
  [NativeComponent("probe_grid_component")]
  public class ProbeGridComponent : Component
  {
    public ProbeGridComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// how far across the box is each way. it stands about the object's place, square to
    ///  the world
    [NativeField("size")]
    public Vec3 Size { get => GetVec3(); set => SetVec3(value); }
    /// cells each way, a probe in the middle of each. 64 probes at most in all
    [NativeField("count_x")]
    public uint CountX { get => GetU32(); set => SetU32(value); }
    [NativeField("count_y")]
    public uint CountY { get => GetU32(); set => SetU32(value); }
    [NativeField("count_z")]
    public uint CountZ { get => GetU32(); set => SetU32(value); }
    /// how far inside the box's side the grid's light gives way to the sky's
    [NativeField("fade")]
    public float Fade { get => GetF32(); set => SetF32(value); }
    /// how strong the grid's light is
    [NativeField("intensity")]
    public float Intensity { get => GetF32(); set => SetF32(value); }
    /// how many times it was asked to be drawn again
    [NativeField("captures")]
    public uint Captures { get => GetU32(); set => SetU32(value); }

    /// has the scene drawn again from every probe, two faces a frame from the next frame
    ///  on: after something it lights was moved, or a light was changed
    public void Capture()
    {
      Captures = Captures + 1;
    }
  }
}
