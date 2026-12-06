using System;
using Other.UI;

namespace Other.Editor
{
  /// the buttons at the top left of the Scene View: which tool is the active one, and
  ///  which axes its handles are along. each shows a glyph of the Nerd Font the UI is
  ///  drawn with, and says its name and its key when the pointer rests on it. the keys for
  ///  the same are the editor's commands
  [SceneTool("toolbar", Title = "Toolbar", Always = true, Order = -100)]
  public class SceneToolbar : SceneTool
  {
    /// a glyph of the font, and how far right of its place in a line its drawing's middle
    ///  is, as a part of the font's size: these glyphs are wider than the step the font
    ///  takes for them, so one put in the middle by that step sits to the right
    private readonly record struct Symbol(string Glyph, float Right);

    private static readonly Vec4 kChosen = new Vec4(0.93f, 0.62f, 0.14f, 0.85f);
    /// between a glyph and the edge of its button, above and below
    private const float kPadding = 4f;

    private static readonly string[] kTools = { "select", "move", "rotate", "scale" };
    private static readonly string[] kLabels = { "Select", "Move", "Rotate", "Scale" };
    private static readonly string[] kKeys = { "Q", "W", "E", "R" };
    /// a button's id is its name and not what it shows, so it is the same button
    ///  whichever glyph is on it
    private static readonly string[] kIds = { "###Select", "###Move", "###Rotate", "###Scale" };
    private const string kAxesId = "###Axes";
    private const string kGridId = "###Grid";

    /// a pointer, four arrows, two arrows going round, two arrows going apart
    private static readonly Symbol[] kSymbols =
    {
      new Symbol("\uF245", 0.019f), new Symbol("\uF047", 0.154f), new Symbol("\uF021", 0.099f), new Symbol("\uF065", 0.099f),
    };
    /// a globe for the world's axes and a cube for the object's own
    private static readonly Symbol kWorld = new Symbol("\uF0AC", 0.099f);
    private static readonly Symbol kLocal = new Symbol("\uF1B2", 0.127f);
    /// squares in rows
    private static readonly Symbol kGrid = new Symbol("\uF00A", 0.154f);

    public override void OnSceneView()
    {
      Vec2 at = SceneViewport.Position;
      UIWidgets.CursorScreenPos = new Vec2(at.X + 8f, at.Y + 8f);

      /// a line of the glyphs' font is as tall as the font's size
      Theme.PushFont(FontRole.Icons);
      float side = UIWidgets.CalcTextSize(kGrid.Glyph).Y + kPadding * 2f;
      Theme.PopFont();

      string active = SceneTools.Active?.Name ?? "select";
      for (int i = 0; i < kTools.Length; i++)
      {
        if (i > 0)
        {
          UIWidgets.SameLine(0f, 4f);
        }
        if (SymbolButton(kIds[i], kSymbols[i], kTools[i] == active, side))
        {
          SceneTools.Activate(kTools[i]);
        }
        if (UIWidgets.IsItemHovered())
        {
          UIWidgets.SetTooltip($"{kLabels[i]} ({kKeys[i]})");
        }
      }

      UIWidgets.SameLine(0f, 12f);
      bool world = SceneTools.WorldAxes;
      if (SymbolButton(kAxesId, world ? kWorld : kLocal, false, side))
      {
        SceneTools.WorldAxes = !world;
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip(world ? "World (X): the handles are along the world's axes. Press for the active object's own. Hold Ctrl while dragging to go in steps."
                                   : "Local (X): the handles are along the active object's own axes. Press for the world's. Hold Ctrl while dragging to go in steps.");
      }

      UIWidgets.SameLine(0f, 12f);
      bool grid = SceneViewport.GridShown;
      if (SymbolButton(kGridId, kGrid, grid, side))
      {
        SceneViewport.GridShown = !grid;
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip("Grid (G): the ground grid");
      }
    }

    /// a square button with a glyph in its middle, lit when what it stands for is on. the
    ///  glyph is drawn over a button with no text, since a button's own text cannot be
    ///  moved left by what the glyph overhangs
    private static bool SymbolButton(string id, Symbol symbol, bool lit, float side)
    {
      if (lit)
      {
        UIWidgets.PushStyleColor(StyleColor.Button, kChosen);
      }
      bool pressed = UIWidgets.Button(id, side, side);
      if (lit)
      {
        UIWidgets.PopStyleColor();
      }

      Vec2 min = UIWidgets.ItemRectMin;
      Vec2 max = UIWidgets.ItemRectMax;
      Theme.PushFont(FontRole.Icons);
      Vec2 size = UIWidgets.CalcTextSize(symbol.Glyph);
      /// on whole pixels, so the glyph is not smeared over two
      float x = MathF.Round((min.X + max.X - size.X) * 0.5f - symbol.Right * size.Y);
      float y = MathF.Round((min.Y + max.Y - size.Y) * 0.5f);
      DrawList.Text(new Vec2(x, y), Theme.Color("core.text"), symbol.Glyph);
      Theme.PopFont();
      return pressed;
    }
  }
}
