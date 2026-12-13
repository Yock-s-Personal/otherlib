using System;
using OtherCsBindings;

namespace Other
{
  /// what a scene's sky is. the first one found in a scene says it; a scene with none has
  ///  the engine's own. where the sun is, its colour and its strength are the directional
  ///  light's that is tagged ObjectTags.kSun
  [NativeComponent("sky_component")]
  public class SkyComponent : Component
  {
    public SkyComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// the sky straight overhead
    [NativeField("zenith_color")]
    public Vec3 ZenithColor { get => GetVec3(); set => SetVec3(value); }
    /// the sky where it meets the ground
    [NativeField("horizon_color")]
    public Vec3 HorizonColor { get => GetVec3(); set => SetVec3(value); }
    /// what is below the horizon
    [NativeField("ground_color")]
    public Vec3 GroundColor { get => GetVec3(); set => SetVec3(value); }
    /// how large the sun is drawn: degrees from its middle to its edge
    [NativeField("sun_size")]
    public float SunSize { get => GetF32(); set => SetF32(value); }
    /// a picture of the whole sky laid flat, from a texture a script holds; null for none.
    ///  with one the background is the picture
    [NativeField("texture_asset_id")]
    public AssetHold? TextureAsset { set => SetAsset(value); }
    /// how far the picture is turned about the upward axis, in degrees
    [NativeField("rotation")]
    public float Rotation { get => GetF32(); set => SetF32(value); }
    /// how strong the picture is drawn
    [NativeField("intensity")]
    public float Intensity { get => GetF32(); set => SetF32(value); }
  }
}
