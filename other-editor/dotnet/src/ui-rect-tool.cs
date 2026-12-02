using Other;
using Other.UI;

namespace Other.Editor
{
#nullable enable
  /// the game's UI edited in the Scene View, where every canvas is in the world. a click
  ///  there selects an element as it selects a model; the selected element's rectangle
  ///  has a frame that is dragged to move it, and its corners and edges are dragged to
  ///  size it. the rectangle is one handle of Handles, in the canvas's own units, so the
  ///  same for a canvas of the screen and one in the world
  [SceneTool("ui-rect", Title = "UI Rectangle", Always = true, Order = 900)]
  public class UIRectTool : SceneTool
  {
    private static readonly Vec4 kFrame = new(0.25f, 0.65f, 1f, 1f);
    private static readonly Vec4 kCanvas = new(1f, 1f, 1f, 0.55f);
    private static readonly Vec4 kBorrowed = new(0.25f, 0.65f, 1f, 0.55f);
    private static readonly Vec4 kHandle = new(1f, 1f, 1f, 1f);
    private static readonly Vec4 kTaken = new(1f, 0.8f, 0.2f, 1f);
    /// half the width of a corner's dot, in the screen's units
    private const float kDot = 4f;
    /// a rectangle is not dragged thinner than this, in its canvas's units
    private const float kSmallest = 1f;

    private static readonly ulong kHandleId = Handles.Id("ui-rect.frame");

    private bool dragging;
    private EditScope edit;
    private SceneObject? dragged;
    private Vec2 offset_min_start;
    private Vec2 offset_max_start;
    private Vec2 rect_min_start;
    private Vec2 rect_max_start;
    /// the drag has moved it: one that has not is no undo step
    private bool changed;

    public override void OnSceneView()
    {
      SceneObject? selected = Selection.Active;
      if (selected == null || !selected.IsAlive)
      {
        End(false);
        return;
      }

      /// a canvas shows where it is, and what is laid out in it
      if (selected.HasComponent<UICanvas>())
      {
        End(false);
        DrawCanvas(selected.ObjectID);
        return;
      }
      if (!CanvasView.ElementRect(selected, out ulong canvas, out Vec2 min, out Vec2 max) || !CanvasView.Frame(canvas, out Vec3 origin, out Vec3 across, out Vec3 upward))
      {
        End(false);
        return;
      }
      DrawCanvas(canvas);

      /// what is drawn in the rectangle above it is shown where it is, and is moved by
      ///  the object that has the rectangle
      if (!selected.HasComponent<UIRect>())
      {
        End(false);
        DrawRect(origin, across, upward, min, max, kBorrowed, 0, 0, false, false);
        return;
      }

      /// a playing scene's UI is the game's to press: it is shown and not dragged
      if (Playback.State != PlaybackState.Stopped)
      {
        End(false);
        DrawRect(origin, across, upward, min, max, kFrame, 0, 0, false);
        return;
      }

      Vec2 low = min;
      Vec2 high = max;
      HandleState state = Handles.Rect(kHandleId, origin, across, upward, ref low, ref high, out int part_x, out int part_y, kSmallest);
      bool held = (state & (HandleState.Hot | HandleState.Active)) != 0;

      if ((state & HandleState.Started) != 0)
      {
        Begin(selected, min, max, part_x == 0 && part_y == 0);
      }
      if (dragging && ReferenceEquals(dragged, selected))
      {
        if ((state & HandleState.Cancelled) != 0)
        {
          End(false);
        }
        else
        {
          /// a corner is where its anchor is plus its offset, so moving a corner by some
          ///  of the canvas's units is adding them to its offset, whatever the anchors are
          if ((state & HandleState.Changed) != 0)
          {
            UIRect area = selected.GetComponent<UIRect>();
            area.OffsetMin = offset_min_start + (low - rect_min_start);
            area.OffsetMax = offset_max_start + (high - rect_max_start);
            changed = true;
          }
          if ((state & HandleState.Ended) != 0)
          {
            End(changed);
          }
        }
      }
      DrawRect(origin, across, upward, low, high, kFrame, part_x, part_y, held);
    }

    private static void DrawCanvas(ulong canvas)
    {
      if (CanvasView.Frame(canvas, out Vec3 origin, out Vec3 across, out Vec3 upward) && CanvasView.Area(canvas, out Vec2 min, out Vec2 max))
      {
        Vec3 a = origin + across * min.X + upward * min.Y;
        Vec3 b = origin + across * max.X + upward * min.Y;
        Vec3 c = origin + across * max.X + upward * max.Y;
        Vec3 d = origin + across * min.X + upward * max.Y;
        Handles.Line(a, b, kCanvas, 1f);
        Handles.Line(b, c, kCanvas, 1f);
        Handles.Line(c, d, kCanvas, 1f);
        Handles.Line(d, a, kCanvas, 1f);
      }
    }

    /// the frame, and a dot at each corner, which is what is dragged: what the pointer is
    ///  on, or has hold of, in another colour. a frame that is not dragged has no dots
    private static void DrawRect(Vec3 origin, Vec3 across, Vec3 upward, Vec2 min, Vec2 max, Vec4 color, int part_x, int part_y, bool held, bool dots = true)
    {
      bool whole = held && part_x == 0 && part_y == 0;
      for (int side = 0; side < 4; side++)
      {
        /// the bottom, the right, the top and the left
        int x = side == 1 ? 1 : side == 3 ? -1 : 0;
        int y = side == 0 ? -1 : side == 2 ? 1 : 0;
        Vec3 from = origin + across * (x > 0 ? max.X : min.X) + upward * (y > 0 ? max.Y : min.Y);
        Vec3 to = origin + across * (x < 0 ? min.X : max.X) + upward * (y < 0 ? min.Y : max.Y);
        bool taken = whole || (held && ((x != 0 && x == part_x) || (y != 0 && y == part_y)));
        Handles.Line(from, to, taken ? kTaken : color, 1.5f);
      }
      for (int y = -1; dots && y <= 1; y += 2)
      {
        for (int x = -1; x <= 1; x += 2)
        {
          Vec3 at = origin + across * (x < 0 ? min.X : max.X) + upward * (y < 0 ? min.Y : max.Y);
          bool taken = held && part_x == x && part_y == y;
          Handles.Dot(at, kDot + 1f, color);
          Handles.Dot(at, kDot, taken ? kTaken : kHandle);
        }
      }
    }

    private void Begin(SceneObject element, Vec2 min, Vec2 max, bool whole)
    {
      End(false);
      UIRect area = element.GetComponent<UIRect>();
      dragged = element;
      rect_min_start = min;
      rect_max_start = max;
      changed = false;
      offset_min_start = area.OffsetMin;
      offset_max_start = area.OffsetMax;
      edit = Edits.Begin($"{(whole ? "Move" : "Resize")} {element.Name}");
      dragging = true;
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
