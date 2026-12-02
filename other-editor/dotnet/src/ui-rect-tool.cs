using Other;
using Other.UI;

namespace Other.Editor
{
#nullable enable
  /// the game's UI edited where it is drawn. while the scene is stopped a click in the Game
  ///  View selects the topmost element under the pointer, and the selected element's
  ///  rectangle has a frame that is dragged to move it and eight handles that are dragged
  ///  to size it. everything is worked out in the canvas's own units: where the pointer is
  ///  in a canvas, and where a point of a canvas is in the picture, are asked of CanvasView
  [SceneTool("ui-rect", Title = "UI Rectangle", Always = true, Order = 900)]
  public class UIRectTool : SceneTool
  {
    /// which part of a rectangle a drag has hold of: the whole of it, or the side or corner
    ///  its low and high edges are moved by
    private struct Part
    {
      /// -1 the low edge moves with the pointer, 1 the high edge, 0 neither
      public int x;
      public int y;
      public bool whole;
    }

    private static readonly Vec4 kFrame = new(0.25f, 0.65f, 1f, 1f);
    private static readonly Vec4 kHandle = new(1f, 1f, 1f, 1f);
    private static readonly Vec4 kTaken = new(1f, 0.8f, 0.2f, 1f);
    /// half the side of a handle, and how near the pointer has to be to take one, in pixels
    private const float kHandleHalf = 4f;
    private const float kReach = 7f;
    /// a rectangle is not dragged thinner than this, in its canvas's units
    private const float kSmallest = 1f;

    private bool dragging;
    private EditScope edit;
    private SceneObject? dragged;
    private ulong dragged_canvas;
    private Part part;
    private Vec2 pointer_start;
    private Vec2 offset_min_start;
    private Vec2 offset_max_start;
    private Vec2 size_start;
    /// a press took hold of the rectangle: its release is the end of a drag and no click
    private bool press_taken;

    public override void OnSceneView()
    {
    }

    public override void OnGameView()
    {
      /// a playing scene's UI is the game's to press, and is not edited
      if (!GameView.Shown || Playback.State != PlaybackState.Stopped)
      {
        End(false);
        return;
      }

      Vec2 corner = GameView.Position;
      Vec2 pointer = GameView.Pointer;
      SceneObject? selected = Selection.Active;
      bool has_frame = false;

      if (dragging)
      {
        Drag(pointer);
      }

      if (selected != null && selected.IsAlive && selected.HasComponent<UIRect>() && CanvasView.ElementRect(selected, out ulong canvas, out Vec2 min, out Vec2 max))
      {
        has_frame = true;
        Part under = dragging ? part : PartAt(canvas, min, max, pointer);
        bool any = under.whole || under.x != 0 || under.y != 0;
        DrawFrame(corner, canvas, min, max, under, any);

        if (!dragging && any && GameView.Hovered && UIWidgets.IsMouseClicked(MouseButton.Left) && CanvasView.ToCanvas(canvas, pointer, out Vec2 at))
        {
          Begin(selected, canvas, under, at, max - min);
        }
      }

      if (dragging && UIWidgets.IsKeyPressed(Key.Escape, false))
      {
        End(false);
      }
      else if (dragging && !UIWidgets.IsMouseDown(MouseButton.Left))
      {
        End(true);
      }

      /// a click that took hold of nothing picks what is under it
      if (GameView.Clicked && !press_taken)
      {
        SceneObject? picked = CanvasView.ElementAt(pointer);
        if (picked != null || has_frame)
        {
          Selection.Set(picked);
        }
      }
      if (!UIWidgets.IsMouseDown(MouseButton.Left))
      {
        press_taken = false;
      }
    }

    /// the part of a rectangle the pointer is on: a handle before the inside
    private static Part PartAt(ulong canvas, Vec2 min, Vec2 max, Vec2 pointer)
    {
      Part none = default;
      if (!GameView.Hovered || !CanvasView.ToPicture(canvas, min, out Vec2 low) || !CanvasView.ToPicture(canvas, max, out Vec2 high))
      {
        return none;
      }
      /// in the picture y grows downward: the canvas's top edge is the smaller y
      float left = low.X, right = high.X, top = high.Y, bottom = low.Y;
      float middle_x = (left + right) * 0.5f, middle_y = (top + bottom) * 0.5f;
      for (int y = -1; y <= 1; y++)
      {
        for (int x = -1; x <= 1; x++)
        {
          if (x == 0 && y == 0)
          {
            continue;
          }
          float at_x = x < 0 ? left : x > 0 ? right : middle_x;
          float at_y = y < 0 ? bottom : y > 0 ? top : middle_y;
          if (System.MathF.Abs(pointer.X - at_x) <= kReach && System.MathF.Abs(pointer.Y - at_y) <= kReach)
          {
            return new Part { x = x, y = y };
          }
        }
      }
      if (pointer.X >= left && pointer.X <= right && pointer.Y >= top && pointer.Y <= bottom)
      {
        return new Part { whole = true };
      }
      return none;
    }

    private static void DrawFrame(Vec2 corner, ulong canvas, Vec2 min, Vec2 max, Part under, bool any)
    {
      if (!CanvasView.ToPicture(canvas, min, out Vec2 low) || !CanvasView.ToPicture(canvas, max, out Vec2 high))
      {
        return;
      }
      float left = corner.X + low.X, right = corner.X + high.X, top = corner.Y + high.Y, bottom = corner.Y + low.Y;
      float middle_x = (left + right) * 0.5f, middle_y = (top + bottom) * 0.5f;
      DrawList.Rect(new Vec2(left, top), new Vec2(right, bottom), any && under.whole ? kTaken : kFrame, 0f, 1.5f);
      for (int y = -1; y <= 1; y++)
      {
        for (int x = -1; x <= 1; x++)
        {
          if (x == 0 && y == 0)
          {
            continue;
          }
          float at_x = x < 0 ? left : x > 0 ? right : middle_x;
          float at_y = y < 0 ? bottom : y > 0 ? top : middle_y;
          bool taken = any && !under.whole && under.x == x && under.y == y;
          DrawList.RectFilled(new Vec2(at_x - kHandleHalf, at_y - kHandleHalf), new Vec2(at_x + kHandleHalf, at_y + kHandleHalf), taken ? kTaken : kHandle);
          DrawList.Rect(new Vec2(at_x - kHandleHalf, at_y - kHandleHalf), new Vec2(at_x + kHandleHalf, at_y + kHandleHalf), kFrame);
        }
      }
    }

    private void Begin(SceneObject element, ulong canvas, Part taken, Vec2 at, Vec2 size)
    {
      size_start = size;
      UIRect area = element.GetComponent<UIRect>();
      dragged = element;
      dragged_canvas = canvas;
      part = taken;
      pointer_start = at;
      offset_min_start = area.OffsetMin;
      offset_max_start = area.OffsetMax;
      edit = Edits.Begin($"{(taken.whole ? "Move" : "Resize")} {element.Name}");
      dragging = true;
      press_taken = true;
    }

    /// a corner is where its anchor is plus its offset, so moving a corner by some of the
    ///  canvas's units is adding them to its offset, whatever the anchors are
    private void Drag(Vec2 pointer)
    {
      if (dragged == null || !dragged.IsAlive || !dragged.HasComponent<UIRect>() || !CanvasView.ToCanvas(dragged_canvas, pointer, out Vec2 at))
      {
        return;
      }
      Vec2 moved = at - pointer_start;
      Vec2 low = offset_min_start;
      Vec2 high = offset_max_start;
      if (part.whole)
      {
        low += moved;
        high += moved;
      }
      else
      {
        /// an edge stops short of the one across from it
        Vec2 size = size_start;
        if (part.x < 0) { low.X += System.MathF.Min(moved.X, size.X - kSmallest); }
        if (part.x > 0) { high.X += System.MathF.Max(moved.X, kSmallest - size.X); }
        if (part.y < 0) { low.Y += System.MathF.Min(moved.Y, size.Y - kSmallest); }
        if (part.y > 0) { high.Y += System.MathF.Max(moved.Y, kSmallest - size.Y); }
      }
      UIRect area = dragged.GetComponent<UIRect>();
      area.OffsetMin = low;
      area.OffsetMax = high;
    }

    /// the drag is one undo step, or none when it was cancelled and the rectangle put back
    private void End(bool record)
    {
      if (!dragging)
      {
        return;
      }
      dragging = false;
      if (record)
      {
        edit.Dispose();
      }
      else
      {
        if (dragged != null && dragged.IsAlive && dragged.HasComponent<UIRect>())
        {
          UIRect area = dragged.GetComponent<UIRect>();
          area.OffsetMin = offset_min_start;
          area.OffsetMax = offset_max_start;
        }
        edit.Drop();
      }
      dragged = null;
    }
  }
#nullable disable
}
