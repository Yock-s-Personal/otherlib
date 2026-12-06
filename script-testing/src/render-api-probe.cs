using System;
using Other;

/// a camera drawing into a texture and a pass given a value, as C# has them, for the suite
///  to ask. the scene it is asked in has a "Walker" with a camera, and the suite has put a
///  pipeline "probe-pipeline" where the engine's are: a pass "probe-light" whose file sets
///  nothing, and a pass "probe-tone" whose file sets OE_exposure to 0.6
public static class RenderApiProbe
{
  public const string kPipeline = "probe-pipeline";

  private static Texture screen;

  private static SceneObject Walker => SceneObject.Find("Walker");

  /// the Walker's camera draws into a texture made here and not applied. 1 when it drew
  ///  into nothing before, the texture is applied and the camera says its path
  public static int DrawInto()
  {
    screen = new Texture("probe-screen", 8, 4);
    CameraComponent camera = Walker.GetComponent<CameraComponent>();
    bool nothing_before = camera.TargetPath == "";
    return nothing_before && camera.RenderTo(screen) && screen.Applied && camera.TargetPath == screen.Path ? 1 : 0;
  }

  public static int DrawIntoNothing()
  {
    CameraComponent camera = Walker.GetComponent<CameraComponent>();
    return camera.RenderTo(null) && camera.TargetPath == "" ? 1 : 0;
  }

  /// the camera is given the texture again and the texture is let go while it has it
  public static int DrawIntoAndLetGo()
  {
    CameraComponent camera = Walker.GetComponent<CameraComponent>();
    bool given = camera.RenderTo(screen);
    screen.Release();
    return given && !screen.Applied ? 1 : 0;
  }

  /// 1 when the one pipeline and its two passes are named, and a pipeline there is not has none
  public static int NamesAre()
  {
    string[] pipelines = Renderer.Pipelines;
    string[] passes = Renderer.Passes(kPipeline);
    return pipelines.Length == 1 && pipelines[0] == kPipeline && passes.Length == 2 && passes[0] == "probe-light" && passes[1] == "probe-tone" &&
           Renderer.Passes("nothing").Length == 0 ? 1 : 0;
  }

  /// -1 where the pass is given no one number under the name
  public static float Exposure()
  {
    float[]? given = Renderer.GetValue(kPipeline, "probe-tone", "OE_exposure");
    return given != null && given.Length == 1 ? given[0] : -1f;
  }

  public static int SetExposure(float value) => Renderer.SetValue(kPipeline, "probe-tone", "OE_exposure", value) ? 1 : 0;

  /// three numbers where the file sets one: refused
  public static int SetExposureOfAnotherKind() => Renderer.SetValue(kPipeline, "probe-tone", "OE_exposure", new Vec3(1f, 2f, 3f)) ? 1 : 0;

  public static int ClearExposure() => Renderer.ClearValue(kPipeline, "probe-tone", "OE_exposure") ? 1 : 0;

  /// a value of each kind under a name the file does not set. 1 when each is read as set
  public static int SetEachKind()
  {
    bool set = Renderer.SetValue(kPipeline, "probe-light", "steps", 3) &&
               Renderer.SetValue(kPipeline, "probe-light", "offset", new Vec2(0.5f, 0.25f)) &&
               Renderer.SetValue(kPipeline, "probe-light", "tint", new Vec3(0.25f, 0.5f, 0.75f)) &&
               Renderer.SetValue(kPipeline, "probe-light", "edge", new Vec4(1f, 2f, 3f, 4f));
    float[]? steps = Renderer.GetValue(kPipeline, "probe-light", "steps");
    float[]? offset = Renderer.GetValue(kPipeline, "probe-light", "offset");
    float[]? tint = Renderer.GetValue(kPipeline, "probe-light", "tint");
    float[]? edge = Renderer.GetValue(kPipeline, "probe-light", "edge");
    return set && steps != null && steps.Length == 1 && steps[0] == 3f && offset != null && offset.Length == 2 && offset[1] == 0.25f && tint != null && tint.Length == 3 &&
           tint[2] == 0.75f && edge != null && edge.Length == 4 && edge[3] == 4f ? 1 : 0;
  }

  /// a pass and a pipeline there are not: both refused
  public static int SetWhereThereIsNone()
  {
    bool pass = Renderer.SetValue(kPipeline, "nothing", "tint", 1f);
    bool pipeline = Renderer.SetValue("nothing", "probe-light", "tint", 1f);
    return pass || pipeline ? 1 : 0;
  }

  /// 1 when nothing a script set is left
  public static int ClearAll()
  {
    Renderer.ClearValues();
    return Renderer.GetValue(kPipeline, "probe-light", "tint") == null && Renderer.GetValue(kPipeline, "probe-light", "steps") == null ? 1 : 0;
  }
}
