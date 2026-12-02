using Other;
using OtherCsBindings;

namespace Other.Editor
{
  /// the game's UI as it was last laid out, for a tool that edits it in the Scene View,
  ///  where every canvas is in the world: one of the world where its object is, and one
  ///  of the screen where the scene's camera would see it fill the game's picture, or at
  ///  the world's origin for a scene with no camera. a tool works in a canvas's own
  ///  units, and asks here what those are in the world
  public static unsafe class CanvasView
  {
    [NativeFunction("EditorUIElementRect")]
    internal static delegate* unmanaged[Cdecl]<ulong, ulong*, float*, NativeBool32> NativeElementRect;
    [NativeFunction("EditorUICanvasFrame")]
    internal static delegate* unmanaged[Cdecl]<ulong, float*, float*, NativeBool32> NativeCanvasFrame;

    /// an element's rectangle in its canvas's units, from the canvas's bottom left, and
    ///  the canvas it is on. false for an object that is no element, or is not drawn
    public static bool ElementRect(SceneObject element, out ulong canvas, out Vec2 min, out Vec2 max)
    {
      ulong on = 0;
      float* rectangle = stackalloc float[4];
      bool found = element != null && element.IsAlive && NativeElementRect(element.ObjectID, &on, rectangle);
      canvas = found ? on : 0;
      min = found ? new Vec2(rectangle[0], rectangle[1]) : default;
      max = found ? new Vec2(rectangle[2], rectangle[3]) : default;
      return found;
    }

    /// where a canvas is in the world: its bottom left corner, and what one of its units
    ///  is along its x and along its y. a point of it is origin + across * x + upward *
    ///  y. false for an object that is no canvas, or is not drawn
    public static bool Frame(ulong canvas, out Vec3 origin, out Vec3 across, out Vec3 upward)
    {
      float* frame = stackalloc float[9];
      float* rectangle = stackalloc float[4];
      bool found = NativeCanvasFrame(canvas, frame, rectangle);
      origin = found ? new Vec3(frame[0], frame[1], frame[2]) : default;
      across = found ? new Vec3(frame[3], frame[4], frame[5]) : default;
      upward = found ? new Vec3(frame[6], frame[7], frame[8]) : default;
      return found;
    }

    /// a canvas's own rectangle in its units: what the elements right under it are laid
    ///  out in
    public static bool Area(ulong canvas, out Vec2 min, out Vec2 max)
    {
      float* frame = stackalloc float[9];
      float* rectangle = stackalloc float[4];
      bool found = NativeCanvasFrame(canvas, frame, rectangle);
      min = found ? new Vec2(rectangle[0], rectangle[1]) : default;
      max = found ? new Vec2(rectangle[2], rectangle[3]) : default;
      return found;
    }
  }
}
