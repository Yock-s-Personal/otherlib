using System;
using Other;
using Other.Core;

/// the camera, the game's picture and the window as C# has them, for the suite to put
///  beside what Lua and a program did. the scene it is asked in has an "Eye" that is the
///  main camera, a "Spare" with a camera of its own and a "Mark" with none
public static class ViewProbe
{
  private static SceneObject Named(int which) => SceneObject.Find(which == 0 ? "Eye" : which == 1 ? "Spare" : "Mark");

  /// which of them is the main camera: 0, 1 or 2, and -1 when it is none of them
  public static int Main()
  {
    SceneObject main = Camera.Main;
    if (main == null)
    {
      return -1;
    }
    for (int which = 0; which < 3; ++which)
    {
      if (Named(which).ObjectID == main.ObjectID)
      {
        return which;
      }
    }
    return -1;
  }

  public static int SetMain(int which)
  {
    Camera.Main = Named(which);
    return 1;
  }

  public static float ViewSize(int part) => part == 0 ? Camera.ViewSize.X : Camera.ViewSize.Y;

  /// a part of the line under a point of the screen: 0 to 2 where it is from, 3 to 5 the
  ///  way it goes. camera -1 is the main one, else that object's own
  public static float Line(int camera, float x, float y, int part)
  {
    Ray line = camera < 0 ? Camera.ScreenPointToRay(new Vec2(x, y)) : Named(camera).GetComponent<CameraComponent>().ScreenPointToRay(new Vec2(x, y));
    return part switch
    {
      0 => line.Origin.X,
      1 => line.Origin.Y,
      2 => line.Origin.Z,
      3 => line.Direction.X,
      4 => line.Direction.Y,
      _ => line.Direction.Z,
    };
  }

  /// a part of where a place is drawn
  public static float Drawn(int camera, float x, float y, float z, int part)
  {
    Vec3 at = camera < 0 ? Camera.WorldToScreenPoint(new Vec3(x, y, z)) : Named(camera).GetComponent<CameraComponent>().WorldToScreenPoint(new Vec3(x, y, z));
    return part == 0 ? at.X : part == 1 ? at.Y : at.Z;
  }

  /// 0 width, 1 height, 2 full screen, 3 has the keyboard, 4 its title is "Game",
  ///  5 its title is "Mine", 6 in the editor
  public static float Window(int what)
  {
    return what switch
    {
      0 => Other.Window.Size.X,
      1 => Other.Window.Size.Y,
      2 => Other.Window.Fullscreen ? 1f : 0f,
      3 => Other.Window.HasKeyboard ? 1f : 0f,
      4 => Other.Window.Title == "Game" ? 1f : 0f,
      5 => Other.Window.Title == "Mine" ? 1f : 0f,
      _ => Other.Window.InEditor ? 1f : 0f,
    };
  }

  /// 0 its size set to 640 by 480, 1 full screen or not, 2 its title set to "Mine",
  ///  3 the game told to end
  public static int SetWindow(int what, int value)
  {
    switch (what)
    {
      case 0: Other.Window.Size = new IntVec2(640, 480); return 1;
      case 1: Other.Window.Fullscreen = value != 0; return 1;
      case 2: Other.Window.Title = "Mine"; return 1;
      case 3: Application.Quit(); return 1;
      default: return 0;
    }
  }
}
