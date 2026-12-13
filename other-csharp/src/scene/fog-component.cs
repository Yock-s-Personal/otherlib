using System;
using OtherCsBindings;

namespace Other
{
  /// fog between a camera and what it sees. the first one found in a scene, on an object
  ///  with no Post Volume, is the scene's; one on an object with a Post Volume is for a
  ///  camera in that box
  [NativeComponent("fog_component")]
  public class FogComponent : Component
  {
    public FogComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// the colour things fade to
    [NativeField("color")]
    public Vec3 Color { get => GetVec3(); set => SetVec3(value); }
    /// about how much of what is behind it a metre of fog hides. 0: no fog
    [NativeField("density")]
    public float Density { get => GetF32(); set => SetF32(value); }
    /// how far from the camera the fog begins
    [NativeField("start")]
    public float Start { get => GetF32(); set => SetF32(value); }
    /// the height the fog thins from, where HeightFalloff is over 0
    [NativeField("height")]
    public float Height { get => GetF32(); set => SetF32(value); }
    /// how fast the fog thins above Height. 0: the same at every height
    [NativeField("height_falloff")]
    public float HeightFalloff { get => GetF32(); set => SetF32(value); }
    /// the most the fog hides of a thing, however far
    [NativeField("max_cover")]
    public float MaxCover { get => GetF32(); set => SetF32(value); }
    /// how much of the fog lies over the sky
    [NativeField("sky")]
    public float Sky { get => GetF32(); set => SetF32(value); }
  }
}
