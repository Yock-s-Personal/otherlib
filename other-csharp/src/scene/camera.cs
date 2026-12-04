using System;
using OtherCsBindings;

namespace Other
{
  /// the camera the scene is seen through, and the game's picture: the window in a game,
  ///  the Game View in the editor. a point of the screen is in that picture's own points
  ///  from its top left, which is where Input.MousePosition already is
  public static class Camera
  {
    [NativeFunction("CameraMain")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64> NativeMain;
    [NativeFunction("CameraSetMain")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32> NativeSetMain;
    [NativeFunction("CameraViewSize")]
    internal static unsafe delegate* unmanaged[Cdecl]<float*, void> NativeViewSize;
    [NativeFunction("CameraScreenRay")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, float, float*, NativeBool32> NativeScreenRay;
    [NativeFunction("CameraWorldToScreen")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float*, float*, NativeBool32> NativeWorldToScreen;

    /// null when the scene has none. setting it moves the "main-camera" tag to that
    ///  object, which must have a camera
    public static SceneObject Main
    {
      get { unsafe { return SceneObject.FromId(NativeMain()); } }
      set
      {
        if (value == null || !value.IsAlive)
        {
          return;
        }
        unsafe { NativeSetMain(value.ObjectID); }
      }
    }

    /// how wide and how high the game's picture is
    public static Vec2 ViewSize
    {
      get
      {
        unsafe
        {
          float* size = stackalloc float[2];
          NativeViewSize(size);
          return new Vec2(size[0], size[1]);
        }
      }
    }

    /// the line into the scene under a point of the screen, as the main camera sees it.
    ///  a ray of no direction when there is no main camera or no picture
    public static Ray ScreenPointToRay(Vec2 point) => ScreenPointToRay(0, point);

    /// where on the screen a place of the scene is drawn: X and Y in the picture's points,
    ///  Z how far in front of the camera it is, below zero when it is behind
    public static Vec3 WorldToScreenPoint(Vec3 point) => WorldToScreenPoint(0, point);

    internal static Ray ScreenPointToRay(ulong camera, Vec2 point)
    {
      unsafe
      {
        float* line = stackalloc float[6];
        if (!NativeScreenRay(camera, point.X, point.Y, line))
        {
          return new Ray(Vec3.Zero, Vec3.Zero);
        }
        return new Ray(new Vec3(line[0], line[1], line[2]), new Vec3(line[3], line[4], line[5]));
      }
    }

    internal static Vec3 WorldToScreenPoint(ulong camera, Vec3 point)
    {
      unsafe
      {
        float* given = stackalloc float[3] { point.X, point.Y, point.Z };
        float* drawn_at = stackalloc float[3];
        if (!NativeWorldToScreen(camera, given, drawn_at))
        {
          return new Vec3(0f, 0f, -1f);
        }
        return new Vec3(drawn_at[0], drawn_at[1], drawn_at[2]);
      }
    }
  }
}
