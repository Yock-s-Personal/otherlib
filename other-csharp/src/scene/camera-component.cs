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
    [NativeFunction("CameraGetProjection")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, uint*, float*, void> NativeCameraGetProjection;
    [NativeFunction("CameraSetProjection")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, uint, float, void> NativeCameraSetProjection;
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

    /// on: a thing is drawn the same size however far it is, as on a map or a plan
    public bool Orthographic {
      get
      {
        unsafe
        {
          uint projection = 0;
          float size = 0f;
          NativeCameraGetProjection(ObjectId, &projection, &size);
          return projection == 1;
        }
      }
      set
      {
        unsafe
        {
          uint projection = 0;
          float size = 0f;
          NativeCameraGetProjection(ObjectId, &projection, &size);
          NativeCameraSetProjection(ObjectId, value ? 1u : 0u, size);
        }
      }
    }

    /// half the height of what it sees while it is orthographic, in the world's units
    public float Size {
      get
      {
        unsafe
        {
          uint projection = 0;
          float size = 0f;
          NativeCameraGetProjection(ObjectId, &projection, &size);
          return size;
        }
      }
      set
      {
        unsafe
        {
          uint projection = 0;
          float size = 0f;
          NativeCameraGetProjection(ObjectId, &projection, &size);
          NativeCameraSetProjection(ObjectId, projection, value);
        }
      }
    }

    /// on: it draws to the screen beside the main camera, into its rectangle. the main
    ///  camera always does, and one that draws into a texture does not
    [NativeField("on_screen")]
    public bool OnScreen { get => GetBool(); set => SetBool(value); }
    /// where on the screen it draws: x and y from the top left, then width and height,
    ///  each a share of the screen from 0 to 1
    [NativeField("rectangle")]
    public Vec4 Rectangle { get => GetVec4(); set => SetVec4(value); }
    /// among the cameras of the screen the lower is drawn first, a higher one over it
    [NativeField("order")]
    public int Order { get => GetI32(); set => SetI32(value); }
    /// what its picture has where it draws nothing: Sky = 0, Color = 1
    [NativeField("clear")]
    public uint Clear { get => GetU32(); set => SetU32(value); }
    [NativeField("clear_color")]
    public Vec4 ClearColor { get => GetVec4(); set => SetVec4(value); }
    /// the layers it draws, a bit for each as the project names them
    [NativeField("draws_layers")]
    public uint DrawsLayers { get => GetU32(); set => SetU32(value); }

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
