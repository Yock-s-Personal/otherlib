using System.Collections.Generic;
using Other;
using Other.UI;

namespace Other.Editor
{
#nullable enable
  /// what the object editor draws for the game's UI beside the rows every component has
  public static class UIInspector
  {
    private static readonly string[] kLanguages = { "C#", "Lua", "OCMD" };
    private static readonly string[] kAcross = { "Left", "Centre", "Right" };
    private static readonly string[] kUp = { "top", "middle", "bottom" };
    private static readonly List<string> known = new();
    private static int language;
    private static string chosen = "";

    /// nine buttons, one for each place a rectangle can be anchored to of its parent's:
    ///  both anchors go there and the rectangle stays where it is
    public static bool AnchorPresets(SceneObject item)
    {
      if (!item.HasComponent<UIRect>())
      {
        return false;
      }
      bool changed = false;
      UIWidgets.TextDisabled("Anchor to");
      const float side = 24f;
      for (int row = 0; row < 3; row++)
      {
        for (int column = 0; column < 3; column++)
        {
          if (column > 0)
          {
            UIWidgets.SameLine(0f, 2f);
          }
          UIRect area = item.GetComponent<UIRect>();
          var at = new Vec2(column * 0.5f, 1f - row * 0.5f);
          Vec2 low = area.AnchorMin;
          Vec2 high = area.AnchorMax;
          bool is_there = low.X == at.X && low.Y == at.Y && high.X == at.X && high.Y == at.Y;
          string label = $"{(is_there ? "o" : "+")}###anchor:{row}:{column}";
          if (UIWidgets.Button(label, side, side))
          {
            using (Edits.Begin($"Anchor {item.Name}"))
            {
              UIObjects.AnchorTo(item, at);
            }
            changed = true;
          }
          if (UIWidgets.IsItemHovered())
          {
            UIWidgets.SetTooltip($"{kAcross[column]} {kUp[row]} of its parent");
          }
        }
      }
      return changed;
    }

    /// under a button's own rows: a function chosen from what the project has, by its
    ///  language, and added to what a click runs. a name can still be typed in the list
    public static bool FunctionPicker(SceneObject item)
    {
      if (!item.HasComponent<UIButton>())
      {
        return false;
      }
      bool changed = false;
      UIWidgets.TextDisabled("Add a function the project has");
      UIWidgets.SetNextItemWidth(90f);
      if (UIWidgets.BeginCombo("##language", kLanguages[language]))
      {
        for (int i = 0; i < kLanguages.Length; i++)
        {
          if (UIWidgets.Selectable(kLanguages[i], i == language) && i != language)
          {
            language = i;
            chosen = "";
          }
        }
        UIWidgets.EndCombo();
      }
      UIWidgets.SameLine();
      UIWidgets.SetNextItemWidth(UIWidgets.GetContentRegionAvail().X - 60f);
      if (UIWidgets.BeginCombo("##function", chosen.Length > 0 ? chosen : "choose..."))
      {
        known.Clear();
        known.AddRange(language == 0 ? GameUI.ClickCallbacks() : SceneGraph.KnownFunctions((FunctionLanguage)language));
        if (known.Count == 0)
        {
          UIWidgets.TextDisabled("the project has none");
        }
        for (int i = 0; i < known.Count; i++)
        {
          if (UIWidgets.Selectable(known[i], known[i] == chosen))
          {
            chosen = known[i];
          }
        }
        UIWidgets.EndCombo();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Add###add-function") && chosen.Length > 0)
      {
        using (Edits.Begin($"Add Function to {item.Name}"))
        {
          item.GetComponent<UIButton>().AddFunction((UIFunctionLanguage)language, chosen);
        }
        changed = true;
      }
      return changed;
    }
  }
#nullable disable
}
