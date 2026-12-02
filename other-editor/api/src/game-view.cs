using Other;
using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  /// the editor's view of the game as its camera draws it, with the game's UI over it
  public static unsafe class GameView
  {
    [NativeFunction("EditorGameViewState")]
    internal static delegate* unmanaged[Cdecl]<float*, uint> NativeState;

    private const uint kShown = 1u << 0;
    private const uint kHovered = 1u << 1;
    private const uint kClicked = 1u << 2;

    private static uint State(out Vec2 position, out Vec2 size)
    {
      float* rectangle = stackalloc float[4];
      uint state = NativeState(rectangle);
      position = new Vec2(rectangle[0], rectangle[1]);
      size = new Vec2(rectangle[2], rectangle[3]);
      return state;
    }

    /// its window is open and in front, so its picture is on the screen
    public static bool Shown => (State(out _, out _) & kShown) != 0;
    /// the pointer is over the picture with nothing in front of it
    public static bool Hovered => (State(out _, out _) & kHovered) != 0;
    /// the left button was pressed and let go on the picture this frame, the pointer not
    ///  dragged between
    public static bool Clicked => (State(out _, out _) & kClicked) != 0;

    /// where the picture is on the screen, and how big
    public static Vec2 Position
    {
      get
      {
        State(out Vec2 position, out _);
        return position;
      }
    }

    public static Vec2 Size
    {
      get
      {
        State(out _, out Vec2 size);
        return size;
      }
    }

    /// where the pointer is in the picture, in its pixels from its top left
    public static Vec2 Pointer => UIWidgets.MousePos - Position;
  }

  /// the game's UI as it was last laid out, for a tool that edits it. a tool works in a
  ///  canvas's own units and asks here for the two things that are the screen's: where a
  ///  point of the picture is in a canvas, and where a point of a canvas is in the picture
  public static unsafe class CanvasView
  {
    [NativeFunction("EditorUIElementAt")]
    internal static delegate* unmanaged[Cdecl]<float, float, ulong*, ulong> NativeElementAt;
    [NativeFunction("EditorUIElementRect")]
    internal static delegate* unmanaged[Cdecl]<ulong, ulong*, float*, NativeBool32> NativeElementRect;
    [NativeFunction("EditorUIToCanvas")]
    internal static delegate* unmanaged[Cdecl]<ulong, float, float, float*, NativeBool32> NativeToCanvas;
    [NativeFunction("EditorUIToPicture")]
    internal static delegate* unmanaged[Cdecl]<ulong, float, float, float*, NativeBool32> NativeToPicture;

    /// the topmost element at a point of the picture, which is in the picture's pixels
    ///  from its top left; null where there is none
    public static SceneObject? ElementAt(Vec2 picture_point)
    {
      ulong canvas = 0;
      ulong found = NativeElementAt(picture_point.X, picture_point.Y, &canvas);
      return found != 0 ? SceneObject.FromId(found) : null;
    }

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

    /// a point of the picture as a point of a canvas, and a point of a canvas as a point
    ///  of the picture. false for an object that is no canvas, or is not drawn
    public static bool ToCanvas(ulong canvas, Vec2 picture_point, out Vec2 canvas_point)
    {
      float* point = stackalloc float[2];
      bool found = NativeToCanvas(canvas, picture_point.X, picture_point.Y, point);
      canvas_point = found ? new Vec2(point[0], point[1]) : default;
      return found;
    }

    public static bool ToPicture(ulong canvas, Vec2 canvas_point, out Vec2 picture_point)
    {
      float* point = stackalloc float[2];
      bool found = NativeToPicture(canvas, canvas_point.X, canvas_point.Y, point);
      picture_point = found ? new Vec2(point[0], point[1]) : default;
      return found;
    }
  }
}
