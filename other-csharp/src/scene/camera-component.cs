using System;
using OtherCsBindings;

namespace Other
{
  /// The scene renders from the camera tagged "main-camera"; the camera struct itself is
  /// the pose source (not the object's transform), so the pose verbs write it directly.
  [NativeComponent("camera_component")]
  public class CameraComponent : Component
  {
    [NativeFunction("CameraGetPosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeCameraGetPosition;
    [NativeFunction("CameraLookFrom")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeCameraLookFrom;
    [NativeFunction("CameraGetDirection")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeCameraGetDirection;
    [NativeFunction("CameraLookAt")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, void> NativeCameraLookAt;
    [NativeFunction("CameraLook")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float, float, float, float, void> NativeCameraLook;
    [NativeFunction("CameraGetFov")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeCameraGetFov;
    [NativeFunction("CameraSetFov")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, void> NativeCameraSetFov;
    [NativeFunction("CameraGetClipPlanes")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, float*, void> NativeCameraGetClipPlanes;
    [NativeFunction("CameraSetClipPlanes")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, void> NativeCameraSetClipPlanes;
    [NativeFunction("CameraGetFocus")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, float*, void> NativeCameraGetFocus;
    [NativeFunction("CameraSetFocus")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, void> NativeCameraSetFocus;
    [NativeFunction("CameraSetTarget")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt64, NativeBool32> NativeCameraSetTarget;
    [NativeFunction("CameraTarget")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeCameraTarget;

    public CameraComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// moving keeps the current view direction
    public Vec3 Position {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeCameraGetPosition(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
      set
      {
        unsafe
        {
          NativeCameraLookFrom(ObjectId, value.X, value.Y, value.Z);
        }
      }
    }

    public Vec3 Direction {
      get
      {
        unsafe
        {
          float* v = stackalloc float[3];
          NativeCameraGetDirection(ObjectId, v);
          return new Vec3(v[0], v[1], v[2]);
        }
      }
    }

    /// aims from the current position
    public void LookAt(Vec3 target)
    {
      unsafe
      {
        NativeCameraLookAt(ObjectId, target.X, target.Y, target.Z);
      }
    }

    public void Look(Vec3 position, Vec3 target)
    {
      unsafe
      {
        NativeCameraLook(ObjectId, position.X, position.Y, position.Z, target.X, target.Y, target.Z);
      }
    }

    public float Fov {
      get
      {
        unsafe
        {
          return NativeCameraGetFov(ObjectId);
        }
      }
      set
      {
        unsafe
        {
          NativeCameraSetFov(ObjectId, value);
        }
      }
    }

    public float NearPlane {
      get
      {
        unsafe
        {
          float near = 0f, far = 0f;
          NativeCameraGetClipPlanes(ObjectId, &near, &far);
          return near;
        }
      }
      set
      {
        unsafe
        {
          float near = 0f, far = 0f;
          NativeCameraGetClipPlanes(ObjectId, &near, &far);
          NativeCameraSetClipPlanes(ObjectId, value, far);
        }
      }
    }

    public float FarPlane {
      get
      {
        unsafe
        {
          float near = 0f, far = 0f;
          NativeCameraGetClipPlanes(ObjectId, &near, &far);
          return far;
        }
      }
      set
      {
        unsafe
        {
          float near = 0f, far = 0f;
          NativeCameraGetClipPlanes(ObjectId, &near, &far);
          NativeCameraSetClipPlanes(ObjectId, near, value);
        }
      }
    }

    /// its depth of field, in degrees: how wide its lens is seen from the place it is
    ///  focused on. at 0 everything is sharp
    public float DefocusAngle {
      get
      {
        unsafe
        {
          float angle = 0f, distance = 0f;
          NativeCameraGetFocus(ObjectId, &angle, &distance);
          return angle;
        }
      }
      set
      {
        unsafe
        {
          float angle = 0f, distance = 0f;
          NativeCameraGetFocus(ObjectId, &angle, &distance);
          NativeCameraSetFocus(ObjectId, value, distance);
        }
      }
    }

    /// how far before it a thing is sharp, where it has a defocus angle
    public float FocusDistance {
      get
      {
        unsafe
        {
          float angle = 0f, distance = 0f;
          NativeCameraGetFocus(ObjectId, &angle, &distance);
          return distance;
        }
      }
      set
      {
        unsafe
        {
          float angle = 0f, distance = 0f;
          NativeCameraGetFocus(ObjectId, &angle, &distance);
          NativeCameraSetFocus(ObjectId, angle, value);
        }
      }
    }

    /// the scene is drawn from this camera into the texture, each frame from the next,
    ///  until null is given or the play stops. the picture has the texture's shape and is
    ///  the engine's: the texture's own pixels are not it, and Apply puts them back over
    ///  it until the next frame. a texture not yet applied is applied. false, with why in
    ///  the log, where nothing is drawn or the object has no camera
    public bool RenderTo(Texture? texture)
    {
      ulong asset = 0;
      if (texture != null)
      {
        if (!texture.Applied && !texture.Apply())
        {
          return false;
        }
        asset = texture.AssetId;
      }
      unsafe
      {
        return NativeCameraSetTarget(ObjectId, asset);
      }
    }

    /// the path of the texture this camera draws into; empty for none
    public string TargetPath
    {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeCameraTarget(ObjectId));
        }
      }
    }

    /// the line into the scene under a point of the game's picture, as this camera would
    ///  see it. Camera.ScreenPointToRay is the main camera's
    public Ray ScreenPointToRay(Vec2 point) => Camera.ScreenPointToRay(ObjectId, point);

    /// where this camera would draw a place of the scene: X and Y in the picture's
    ///  points, Z how far in front, below zero behind
    public Vec3 WorldToScreenPoint(Vec3 point) => Camera.WorldToScreenPoint(ObjectId, point);
  }
}
