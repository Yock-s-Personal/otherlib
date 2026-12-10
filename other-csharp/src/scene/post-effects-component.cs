using System;
using OtherCsBindings;

namespace Other
{
  /// how a scene's lit picture is finished: exposure and tone curve, bloom, colour
  ///  grading, vignette and grain. the first one found in a scene says it; a scene with
  ///  none is drawn with the pipeline's own exposure and none of the rest
  [NativeComponent("post_effects_component")]
  public class PostEffectsComponent : Component
  {
    public PostEffectsComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// what the lit picture is multiplied by before the tone curve
    [NativeField("exposure")]
    public float Exposure { get => GetF32(); set => SetF32(value); }
    /// how the brightest of the picture is brought down: Aces = 0, Reinhard = 1, None = 2
    [NativeField("tone_curve")]
    public uint ToneCurve { get => GetU32(); set => SetU32(value); }
    /// how strong the glow about what is bright is. 0: none
    [NativeField("bloom")]
    public float Bloom { get => GetF32(); set => SetF32(value); }
    /// how bright a place is before it glows
    [NativeField("bloom_threshold")]
    public float BloomThreshold { get => GetF32(); set => SetF32(value); }
    /// 0 keeps the glow close, 1 spreads it wide
    [NativeField("bloom_spread")]
    public float BloomSpread { get => GetF32(); set => SetF32(value); }
    /// 1 leaves the picture as it is
    [NativeField("contrast")]
    public float Contrast { get => GetF32(); set => SetF32(value); }
    /// 1 leaves the colours as they are, 0 is grey
    [NativeField("saturation")]
    public float Saturation { get => GetF32(); set => SetF32(value); }
    /// what the picture's light is multiplied by
    [NativeField("color_filter")]
    public Vec3 ColorFilter { get => GetVec3(); set => SetVec3(value); }
    /// under 0 cooler, over 0 warmer, to 1 either way
    [NativeField("temperature")]
    public float Temperature { get => GetF32(); set => SetF32(value); }
    /// how dark the corners of the game's picture are drawn
    [NativeField("vignette")]
    public float Vignette { get => GetF32(); set => SetF32(value); }
    /// how far from the picture's middle the darkening begins
    [NativeField("vignette_size")]
    public float VignetteSize { get => GetF32(); set => SetF32(value); }
    /// how strong the film grain in the game's picture is
    [NativeField("grain")]
    public float Grain { get => GetF32(); set => SetF32(value); }
    /// how far the exposure goes toward the one each view's own picture asks for. 0: none
    [NativeField("auto_exposure")]
    public float AutoExposure { get => GetF32(); set => SetF32(value); }
    /// the least and the most the exposure taken from the picture may be
    [NativeField("exposure_min")]
    public float ExposureMin { get => GetF32(); set => SetF32(value); }
    [NativeField("exposure_max")]
    public float ExposureMax { get => GetF32(); set => SetF32(value); }
    /// how fast the exposure follows the picture
    [NativeField("exposure_speed")]
    public float ExposureSpeed { get => GetF32(); set => SetF32(value); }
    /// how much of what moved in a frame is spread along its way, in the game's picture:
    ///  the share of the frame a camera's shutter is open. 0: none
    [NativeField("motion_blur")]
    public float MotionBlur { get => GetF32(); set => SetF32(value); }
    /// how the picture's edges are smoothed: None = 0, Fxaa = 1, Smaa = 2, Temporal = 3.
    ///  Temporal is for the game's picture only
    [NativeField("anti_aliasing")]
    public uint AntiAliasing { get => GetU32(); set => SetU32(value); }
  }
}
