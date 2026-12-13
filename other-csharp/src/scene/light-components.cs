using System;
using OtherCsBindings;

namespace Other
{
  [NativeComponent("point_light_component")]
  public class PointLightComponent : Component
  {
    [NativeFunction("PointLightGetPosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativePointLightGetPosition;
    [NativeFunction("PointLightSetPosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativePointLightSetPosition;
    [NativeFunction("PointLightGetColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativePointLightGetColor;
    [NativeFunction("PointLightSetColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, float, void> NativePointLightSetColor;

    public PointLightComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// local offset from the owning object; the renderer applies the world transform
    public Vec3 Position {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativePointLightGetPosition(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
      set
      {
        unsafe
        {
          NativePointLightSetPosition(ObjectId, value.X, value.Y, value.Z);
        }
      }
    }

    public Vec4 Color {
      get
      {
        unsafe
        {
          float* v = stackalloc float[4];
          NativePointLightGetColor(ObjectId, v);
          return new Vec4(v[0], v[1], v[2], v[3]);
        }
      }
      set
      {
        unsafe
        {
          NativePointLightSetColor(ObjectId, value.X, value.Y, value.Z, value.W);
        }
      }
    }

    /// how strong it is: its colour is multiplied by this, and the colour's fourth number
    ///  is not read. it is what a white surface facing the light shows one unit away
    [NativeField("light.intensity")]
    public float Intensity { get => GetF32(); set => SetF32(value); }
    /// how far it reaches: it falls off by the square of the distance and has come to
    ///  nothing here
    [NativeField("light.range")]
    public float Range { get => GetF32(); set => SetF32(value); }
    /// whether what stands in its light shades what is behind it. on, it still needs a
    ///  shadow map, drawn six times: only the few lamps nearest a camera have one
    [NativeField("light.casts_shadows")]
    public bool CastsShadows { get => GetBool(); set => SetBool(value); }
  }

  [NativeComponent("direction_light_component")]
  public class DirectionLightComponent : Component
  {
    [NativeFunction("DirectionLightGetDirection")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeDirectionLightGetDirection;
    [NativeFunction("DirectionLightSetDirection")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeDirectionLightSetDirection;
    [NativeFunction("DirectionLightGetColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeDirectionLightGetColor;
    [NativeFunction("DirectionLightSetColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, float, void> NativeDirectionLightSetColor;

    public DirectionLightComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// TO-the-light convention (matches the sim environment's sun_direction)
    public Vec3 Direction {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeDirectionLightGetDirection(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
      set
      {
        unsafe
        {
          NativeDirectionLightSetDirection(ObjectId, value.X, value.Y, value.Z);
        }
      }
    }

    public Vec4 Color {
      get
      {
        unsafe
        {
          float* v = stackalloc float[4];
          NativeDirectionLightGetColor(ObjectId, v);
          return new Vec4(v[0], v[1], v[2], v[3]);
        }
      }
      set
      {
        unsafe
        {
          NativeDirectionLightSetColor(ObjectId, value.X, value.Y, value.Z, value.W);
        }
      }
    }

    /// how strong it is: its colour is multiplied by this, and the colour's fourth number
    ///  is not read. tagged ObjectTags.kSun it is the scene's sun
    [NativeField("light.intensity")]
    public float Intensity { get => GetF32(); set => SetF32(value); }
    /// false on the scene's sun, the sun casts no shadow. only the sun has one: on any
    ///  other directional light it does nothing
    [NativeField("light.casts_shadows")]
    public bool CastsShadows { get => GetBool(); set => SetBool(value); }
  }

  /// a light in a cone. it shines from its object's place the way its object faces
  ///  (Transform.Forward): turn the object to aim it
  [NativeComponent("spot_light_component")]
  public class SpotLightComponent : Component
  {
    public SpotLightComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// its fourth number is not read: Intensity says how strong it is
    [NativeField("color")]
    public Vec4 Color { get => GetVec4(); set => SetVec4(value); }
    /// its colour is multiplied by this: what a white surface facing it shows one unit away
    [NativeField("intensity")]
    public float Intensity { get => GetF32(); set => SetF32(value); }
    /// how far it reaches: it falls off by the square of the distance and has come to
    ///  nothing here
    [NativeField("range")]
    public float Range { get => GetF32(); set => SetF32(value); }
    /// the whole width of its cone, in degrees
    [NativeField("angle")]
    public float Angle { get => GetF32(); set => SetF32(value); }
    /// the width of the part of the cone at full strength, in degrees: from there to Angle
    ///  it fades
    [NativeField("inner_angle")]
    public float InnerAngle { get => GetF32(); set => SetF32(value); }
    /// what stands in its light shades what is behind it, where a view gives it a shadow
    ///  map: only the few lamps nearest a camera have one
    [NativeField("casts_shadows")]
    public bool CastsShadows { get => GetBool(); set => SetBool(value); }
  }
}
