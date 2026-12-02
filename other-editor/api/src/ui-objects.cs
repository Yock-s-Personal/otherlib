using Other;

namespace Other.Editor
{
#nullable enable
  /// the objects of the game's UI as a menu makes them, each with the components it needs
  public static class UIObjects
  {
    public enum Kind
    {
      Canvas = 0,
      Image,
      Text,
      Button,
    }

    public const int Kinds = 4;

    public static string NameOf(Kind kind)
    {
      return kind switch
      {
        Kind.Canvas => "Canvas",
        Kind.Image => "Image",
        Kind.Text => "Text",
        Kind.Button => "Button",
        _ => "UI Object",
      };
    }

    /// whether what is put under an object is laid out by a canvas: it is a canvas, or
    ///  is under one
    public static bool IsInCanvas(SceneObject? item)
    {
      return CanvasOf(item) != null;
    }

    /// the canvas an object is laid out by: its own, or the nearest above it. null when
    ///  there is none, and nothing of it is drawn
    public static SceneObject? CanvasOf(SceneObject? item)
    {
      for (SceneObject? at = item; at != null && at.IsAlive; at = at.Parent)
      {
        if (at.HasComponent<UICanvas>())
        {
          return at;
        }
      }
      return null;
    }

    /// the object whose rectangle an object is laid out in: itself, or the nearest above
    ///  it that has one. null when there is none below its canvas, and nothing of it is
    ///  drawn
    public static SceneObject? RectangleOf(SceneObject? item)
    {
      for (SceneObject? at = item; at != null && at.IsAlive && !at.HasComponent<UICanvas>(); at = at.Parent)
      {
        if (at.HasComponent<UIRect>())
        {
          return at;
        }
      }
      return null;
    }

    /// the picture a text is written on and a button with none of its own is seen on:
    ///  its own object's, or the nearest above it up to the object whose rectangle it
    ///  uses. null when there is none
    public static SceneObject? PictureUnder(SceneObject? item)
    {
      for (SceneObject? at = item; at != null && at.IsAlive && !at.HasComponent<UICanvas>(); at = at.Parent)
      {
        if (at.HasComponent<UIImage>() && at.GetComponent<UIImage>().Visible)
        {
          return at;
        }
        if (at.HasComponent<UIRect>())
        {
          break;
        }
      }
      return null;
    }

    /// gives an object a rectangle of its own. with one above it, it fills that, and so
    ///  is where it was; with none it is a size of its own about the middle of the
    ///  canvas, as one made from the hierarchy's menu is. the component it is for is
    ///  named as a list of components names it
    public static void GiveRectangle(SceneObject item, string component)
    {
      if (item == null || !item.IsAlive || item.HasComponent<UIRect>())
      {
        return;
      }
      bool one_above = RectangleOf(item) != null;
      item.AddComponent<UIRect>();
      if (one_above)
      {
        return;
      }
      switch (component)
      {
        case "UI Text": Centre(item, 400f, 80f); break;
        case "UI Button": Centre(item, 320f, 96f); break;
        default: Centre(item, 200f, 200f); break;
      }
    }

    /// what a component of the game's UI needs beside it to be seen, added with it. the
    ///  component is named as a list of components names it. a picture is given a
    ///  rectangle of its own, which begins as the one above it and is then sized and
    ///  moved apart from it. a text and a button use the rectangle above them, so one
    ///  is added only where there is none; a button with no picture to be seen on is
    ///  given one; and a new text written on a picture of its own colour is made dark.
    ///  the caller wraps it in the edit the component is added in
    public static void Complete(SceneObject item, string added)
    {
      if (item == null || !item.IsAlive || (added != "UI Image" && added != "UI Text" && added != "UI Button"))
      {
        return;
      }
      if (added == "UI Image" || RectangleOf(item) == null)
      {
        GiveRectangle(item, added);
      }
      if (added == "UI Button" && PictureUnder(item) == null)
      {
        item.AddComponent<UIImage>();
      }
      /// a new text is white and a new picture is white: as the words of a button made
      ///  from the hierarchy's menu are
      if (added == "UI Text" && SameColourAsWhatIsUnder(item))
      {
        item.GetComponent<UIText>().Color = new Vec4(0.1f, 0.1f, 0.1f, 1f);
      }
    }

    /// a text is not seen because it is the colour of the flat picture it is written on
    public static bool SameColourAsWhatIsUnder(SceneObject? item)
    {
      SceneObject? painted = item != null && item.IsAlive && item.HasComponent<UIText>() ? PictureUnder(item) : null;
      if (painted == null || painted.GetComponent<UIImage>().Texture.Length > 0)
      {
        return false;
      }
      Vec4 under = painted.GetComponent<UIImage>().Tint;
      Vec4 own = item!.GetComponent<UIText>().Color;
      const float near = 0.04f;
      return System.MathF.Abs(own.X - under.X) < near && System.MathF.Abs(own.Y - under.Y) < near && System.MathF.Abs(own.Z - under.Z) < near && under.W > 0.5f;
    }

    /// where it is drawn is not its transform's to say: what has a rectangle, or is drawn
    ///  in the one above it, and a canvas of the screen. a canvas in the world is where
    ///  its object is
    public static bool PlacedByLayout(SceneObject? item)
    {
      if (item == null || !item.IsAlive)
      {
        return false;
      }
      if (item.HasComponent<UICanvas>())
      {
        return item.GetComponent<UICanvas>().Space == CanvasSpace.Screen;
      }
      if (item.HasComponent<UIRect>())
      {
        return true;
      }
      return (item.HasComponent<UIImage>() || item.HasComponent<UIText>() || item.HasComponent<UIButton>()) && RectangleOf(item) != null;
    }

    /// makes one under an object, or at the top of the scene for none. an image, a text
    ///  or a button that is not put under a canvas is given a canvas of its own first.
    ///  the caller wraps it in the edit it is to be one undo step of
    public static SceneObject Create(Kind kind, SceneObject? under)
    {
      if (kind == Kind.Canvas)
      {
        SceneObject canvas = SceneObject.Create("Canvas", under);
        canvas.AddComponent<UICanvas>();
        return canvas;
      }

      SceneObject parent = IsInCanvas(under) ? under! : Create(Kind.Canvas, under);
      SceneObject made = SceneObject.Create(NameOf(kind), parent);
      made.AddComponent<UIRect>();
      switch (kind)
      {
        case Kind.Image:
          Centre(made, 200f, 200f);
          made.AddComponent<UIImage>();
          break;

        case Kind.Text:
          Centre(made, 400f, 80f);
          made.AddComponent<UIText>();
          UIText text = made.GetComponent<UIText>();
          text.Text = "Text";
          text.Size = 48f;
          break;

        case Kind.Button:
        {
          Centre(made, 320f, 96f);
          made.AddComponent<UIImage>();
          made.AddComponent<UIButton>();
          /// its words, over the whole of it, dark on the picture's white
          SceneObject label = SceneObject.Create("Label", made);
          label.AddComponent<UIRect>();
          label.AddComponent<UIText>();
          UIText words = label.GetComponent<UIText>();
          words.Text = "Button";
          words.Size = 44f;
          words.Color = new Vec4(0.1f, 0.1f, 0.1f, 1f);
          words.Align = TextAlign.Center;
          words.VerticalAlign = TextVerticalAlign.Middle;
          words.Wrap = false;
          break;
        }

        default:
          break;
      }
      return made;
    }

    /// both anchors to one point of the parent's rectangle, the offsets changed so that
    ///  the rectangle is where it was. without a layout to read the parent's rectangle
    ///  from, as for an element that is hidden, the offsets are left and the rectangle moves
    public static void AnchorTo(SceneObject item, Vec2 anchor)
    {
      UIRect area = item.GetComponent<UIRect>();
      if (CanvasView.ElementRect(item, out ulong canvas, out Vec2 min, out Vec2 max) && ParentRect(item, canvas, out Vec2 parent_min, out Vec2 parent_max))
      {
        Vec2 point = parent_min + (parent_max - parent_min) * anchor;
        area.AnchorMin = anchor;
        area.AnchorMax = anchor;
        area.OffsetMin = min - point;
        area.OffsetMax = max - point;
        return;
      }
      area.AnchorMin = anchor;
      area.AnchorMax = anchor;
    }

    /// the rectangle an element is laid out in: its nearest parent with one, or its canvas's
    public static bool ParentRect(SceneObject item, ulong canvas, out Vec2 min, out Vec2 max)
    {
      for (SceneObject? above = item.Parent; above != null && above.IsAlive; above = above.Parent)
      {
        if (above.ObjectID == canvas)
        {
          return CanvasView.Area(canvas, out min, out max);
        }
        if (above.HasComponent<UIRect>() && CanvasView.ElementRect(above, out _, out min, out max))
        {
          return true;
        }
      }
      min = default;
      max = default;
      return false;
    }

    /// a rectangle of a size, about the middle of its parent's
    private static void Centre(SceneObject item, float width, float height)
    {
      UIRect area = item.GetComponent<UIRect>();
      area.AnchorMin = new Vec2(0.5f, 0.5f);
      area.AnchorMax = new Vec2(0.5f, 0.5f);
      area.OffsetMin = new Vec2(-width * 0.5f, -height * 0.5f);
      area.OffsetMax = new Vec2(width * 0.5f, height * 0.5f);
    }
  }
#nullable disable
}
