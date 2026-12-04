using Other;

/// the twelve shapes as C# draws them, for the suite to count beside what Lua and a
///  program drew. what each is drawn from is written again in the suite. the scene it is
///  asked in has an "Eye" with a camera, a "Floor" with a grid, a "Body" with a model and
///  a "Bare" with nothing
public static class DrawApiProbe
{
  private static Quaternion Turn => Quaternion.FromAxisAngle(new Vec3(0f, 1f, 0f), Mathf.Radians(90f));

  /// draws one of the twelve. 1 when it was asked for
  public static int Shape(int which)
  {
    switch (which)
    {
      case 0: Draw.Line(new Vec3(0f, 0f, 0f), new Vec3(1f, 2f, 3f), new Vec4(1f, 0f, 0f, 1f)); break;
      case 1: Draw.Triangle(new Vec3(0f, 0f, 0f), new Vec3(1f, 0f, 0f), new Vec3(0f, 1f, 0f), new Vec4(0f, 1f, 0f, 1f)); break;
      case 2: Draw.Point(new Vec3(1f, 2f, 3f), new Vec4(0f, 0f, 1f, 1f)); break;
      case 3: Draw.Ray(new Vec3(0f, 1f, 0f), new Vec3(0f, 0f, 2f), 3f, new Vec4(1f, 1f, 0f, 1f)); break;
      case 4: Draw.Arrow(new Vec3(1f, 0f, 0f), new Vec3(0f, 2f, 0f), 3f, new Vec4(1f, 0.5f, 0f, 1f)); break;
      case 5: Draw.AABB(new Vec3(0f, 0f, 0f), new Vec3(1f, 2f, 3f), new Vec4(0f, 1f, 1f, 1f)); break;
      case 6: Draw.OBB(Mat4.TRS(new Vec3(1f, 2f, 3f), Turn, new Vec3(2f, 1f, 4f)), new Vec4(1f, 0f, 1f, 1f)); break;
      case 7: Draw.Sphere(new Vec3(0f, 1f, 0f), 2f, new Vec4(1f, 1f, 1f, 1f)); break;
      case 8: return Draw.Frustum(SceneObject.Find("Eye").GetComponent<CameraComponent>(), new Vec4(0.5f, 0.5f, 0.5f, 1f)) ? 1 : 0;
      case 9: Draw.Transform(Mat4.TRS(new Vec3(1f, 2f, 3f), Turn, new Vec3(1f, 1f, 1f)), 2f); break;
      case 10: Draw.Mesh(SceneObject.Find("Body").ObjectID, Mat4.TRS(new Vec3(1f, 0f, 0f), Turn, new Vec3(2f, 2f, 2f)), new Vec4(1f, 1f, 0f, 0.5f), true); break;
      case 11: Draw.Grid(SceneObject.Find("Floor").GetComponent<GridComponent>()); break;
      default: return 0;
    }
    return 1;
  }

  /// a line in one of the editor's two debug views, which a game has not
  public static int DebugLine(int occluded)
  {
    Draw.Line(new Vec3(0f, 0f, 0f), new Vec3(1f, 2f, 3f), new Vec4(1f, 0f, 0f, 1f), occluded != 0 ? DrawTarget.DebugOccluded : DrawTarget.Debug);
    return 1;
  }

  /// what is asked of an object that has not what the shape is drawn from. 1 when
  ///  nothing was thrown and the camera's was said not to be drawn
  public static int OfBare()
  {
    SceneObject bare = SceneObject.Find("Bare");
    Draw.Mesh(bare.ObjectID, Mat4.Identity, new Vec4(1f, 1f, 1f, 1f));
    Draw.Mesh(SceneObject.Find("Loading").ObjectID, Mat4.Identity, new Vec4(1f, 1f, 1f, 1f));
    Draw.Ray(new Vec3(0f, 0f, 0f), new Vec3(0f, 0f, 0f), 3f, new Vec4(1f, 1f, 1f, 1f));
    return Draw.Frustum(new CameraComponent(bare.ObjectID), new Vec4(1f, 1f, 1f, 1f)) ? 0 : 1;
  }
}
