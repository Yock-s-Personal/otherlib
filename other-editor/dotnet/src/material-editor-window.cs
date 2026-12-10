using System;
using System.Collections.Generic;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// one material, changed on a copy that is the editor's own: its parameters as the
  ///  pipeline has materials say them, its textures, and a picture of it on a ball. the
  ///  scene and the file are as they were until Save
  [EditorWindow("material-editor", Title = "Material", DefaultWidth = 620f, DefaultHeight = 460f)]
  public class MaterialEditorWindow : UIWindow
  {
    private const float kPicture = 240f;
    private const float kMessageSeconds = 6f;
    /// degrees the camera turns for each unit the pointer is dragged over the picture
    private const float kTurn = 0.6f;
    /// ImGui's "this window or any window inside it"
    private const int kThisWindowAndItsChildren = 3;

    private static readonly Vec4 kProblem = new(0.95f, 0.75f, 0.35f, 1f);
    private static readonly AssetKind[] kTextures = { AssetKind.Texture };

    private readonly List<AssetEditor> editors = new();
    /// made once: a claim is made every frame
    private Action? save_claimed;

    /// a value changed without letting go of it is one step of the undo: a field dragged,
    ///  or typed in. which row's, since it ends when that row's field is let go of
    private bool stepping;
    private string stepping_for = "";
    private bool turning;
    private Vec2 turned_from;
    private ulong seen_assets;
    private bool seen;

    private string message = "";
    private float message_left;
    /// the surface shader's path while it is typed, which is not yet the copy's
    private string surface_typed = "";
    private bool surface_typing;
    /// the texts of the rows, made when the copy changes and not each frame
    private ulong labelled;
    private bool labels_made;
    private string heading = "";
    private readonly List<string> row_labels = new();
    private readonly List<string> unset_labels = new();
    private readonly List<string> slot_labels = new();
    private readonly List<string> clear_labels = new();

    protected override void OnInitialize()
    {
      editors.Add(AssetEditors.Register(AssetKind.Material, "Open in the Material Editor", OpenAsset));
      save_claimed = Save;
    }

    protected override void OnShutdown()
    {
      foreach (AssetEditor editor in editors)
      {
        editor.Dispose();
      }
      editors.Clear();
    }

    /// what a double click on a material in the asset browser does
    private string OpenAsset(Asset asset)
    {
      string file = asset.File;
      if (MaterialEdit.IsOpen && MaterialEdit.IsDirty && !SameFile(MaterialEdit.File, file))
      {
        Open();
        return $"'{MaterialEdit.Name}' has changes that are not saved: save them, or revert them, in the material editor first.";
      }
      if (!MaterialEdit.IsOpen || !SameFile(MaterialEdit.File, file))
      {
        string refusal = MaterialEdit.Open(file);
        if (refusal.Length > 0)
        {
          return refusal;
        }
      }
      Open();
      return "";
    }

    private static bool SameFile(string a, string b)
    {
      return string.Equals(a.Replace('\\', '/'), b.Replace('\\', '/'), StringComparison.OrdinalIgnoreCase);
    }

    protected override void OnRenderBody()
    {
      if (!MaterialEdit.IsOpen)
      {
        UIWidgets.TextWrapped("No material is open. Double click one in the Assets window.");
        return;
      }

      /// Ctrl+Z, Ctrl+Y and Ctrl+S are the copy's while this window is the one in front
      if (UIWidgets.IsWindowFocused(kThisWindowAndItsChildren))
      {
        EditFocus.Claim(MaterialEdit.History, save_claimed);
      }
      /// the file may have been written by something else: looked at when the asset
      ///  database says the disk changed, and not each frame
      ulong assets = Assets.Revision;
      if (!seen || assets != seen_assets)
      {
        seen = true;
        seen_assets = assets;
        MaterialEdit.CheckDisk();
      }
      MakeLabels();

      DrawToolbar();
      if (MaterialEdit.ChangedOnDisk)
      {
        UIWidgets.TextColored(kProblem, "The file was written by something else, and this copy has changes of its own.");
        if (UIWidgets.Button("Read the File Again###material-reload"))
        {
          Say(MaterialEdit.Reload());
        }
        UIWidgets.SameLine();
        if (UIWidgets.Button("Keep This Copy###material-keep"))
        {
          MaterialEdit.KeepCopy();
        }
      }
      UIWidgets.Separator();

      Vec2 available = UIWidgets.GetContentRegionAvail();
      float footer = UIWidgets.CalcTextSize("M").Y + 8f;
      float height = MathF.Max(120f, available.Y - footer);
      float picture = MathF.Min(kPicture, MathF.Max(96f, available.X * 0.42f));

      if (UIWidgets.BeginChild("material-picture", picture + 16f, height))
      {
        DrawPicture(picture);
      }
      UIWidgets.EndChild();
      UIWidgets.SameLine();
      if (UIWidgets.BeginChild("material-values", 0f, height, ChildFlags.Borders))
      {
        DrawSurface();
        DrawRows();
        DrawSlots();
      }
      UIWidgets.EndChild();

      if (message_left > 0f)
      {
        message_left -= Time.UnscaledDeltaTime;
        UIWidgets.TextColored(kProblem, message);
      }
      else
      {
        UIWidgets.TextDisabled(MaterialEdit.IsDirty ? "Changed here and not saved: the scene and the file are as they were." : "As its file has it.");
      }
    }

    private void MakeLabels()
    {
      ulong revision = MaterialEdit.Revision;
      if (labels_made && revision == labelled)
      {
        return;
      }
      labels_made = true;
      labelled = revision;
      heading = System.IO.Path.GetFileName(MaterialEdit.File) + (MaterialEdit.IsDirty ? "  (changed, not saved)" : "");
      row_labels.Clear();
      unset_labels.Clear();
      foreach (MaterialRow row in MaterialEdit.Rows)
      {
        row_labels.Add($"{row.Name}###material-row:{row.Name}");
        unset_labels.Add($"x###material-unset:{row.Name}");
      }
      slot_labels.Clear();
      clear_labels.Clear();
      foreach (MaterialSlot slot in MaterialEdit.Slots)
      {
        slot_labels.Add($"{(slot.Path.Length > 0 ? slot.Path : "<none>")}###material-slot:{slot.Name}");
        clear_labels.Add($"x###material-clear:{slot.Name}");
      }
    }

    private void DrawToolbar()
    {
      UIWidgets.BeginDisabled(!MaterialEdit.IsDirty);
      if (UIWidgets.Button("Save###material-save"))
      {
        Save();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Revert###material-revert"))
      {
        Say(MaterialEdit.Reload());
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!MaterialEdit.History.CanUndo);
      if (UIWidgets.Button("Undo###material-undo"))
      {
        MaterialEdit.History.Undo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!MaterialEdit.History.CanRedo);
      if (UIWidgets.Button("Redo###material-redo"))
      {
        MaterialEdit.History.Redo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.Text(heading);
    }

    private void Save()
    {
      if (stepping)
      {
        MaterialEdit.EndStep();
        stepping = false;
      }
      Say(MaterialEdit.Save());
    }

    /// the copy on a ball, turned by dragging on it
    private void DrawPicture(float side)
    {
      UITexture picture = MaterialPreview.Picture(out Vec2 uv_min, out Vec2 uv_max, out bool enabled);
      if (!enabled)
      {
        UIWidgets.TextWrapped("The picture is turned off (`material-preview` in the editor's config). A change is seen where the material is used, once it is saved.");
        return;
      }

      Vec2 at = UIWidgets.CursorPos;
      /// over the picture and not the picture itself, so that a drag turns the ball and
      ///  does not move the window
      UIWidgets.InvisibleButton("###material-ball", side, side);
      bool held = UIWidgets.IsItemActive();
      Vec2 pointer = UIWidgets.MousePos;
      if (held && turning)
      {
        MaterialPreview.Turn((turned_from.X - pointer.X) * kTurn, (pointer.Y - turned_from.Y) * kTurn);
      }
      turning = held;
      turned_from = pointer;

      UIWidgets.CursorPos = at;
      if (picture.IsValid)
      {
        Textures.Image(picture, new Vec2(side, side), uv_min, uv_max);
      }
      else
      {
        UIWidgets.Dummy(side, side);
      }
      UIWidgets.TextDisabled("Drag on it to turn it.");
    }

    /// the material's own shader: its file's path typed, or the file dragged here from
    ///  the asset browser
    private void DrawSurface()
    {
      UIWidgets.SeparatorText("Surface Shader");
      if (!surface_typing)
      {
        surface_typed = MaterialEdit.Surface;
      }
      UIWidgets.SetNextItemWidth(-40f);
      UIWidgets.InputTextWithHint("###material-surface", "none: a .surface file's path from this file", ref surface_typed, 260);
      surface_typing = UIWidgets.IsItemActive();
      if (UIWidgets.IsItemDeactivatedAfterEdit())
      {
        Say(MaterialEdit.SetSurface(surface_typed.Trim().Replace('\\', '/')));
      }
      if (Widgets.AssetDropTarget() is string dropped)
      {
        if (dropped.EndsWith(".surface", StringComparison.OrdinalIgnoreCase))
        {
          Say(MaterialEdit.SetSurface(FromTheFile(dropped)));
        }
        else
        {
          Say("A surface shader is a .surface file.");
        }
      }
      if (MaterialEdit.Surface.Length > 0)
      {
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton("x###material-surface-clear"))
        {
          Say(MaterialEdit.SetSurface(""));
        }
      }

      /// the shader's own numbers are under it, before what every material has
      IReadOnlyList<MaterialRow> rows = MaterialEdit.Rows;
      for (int i = 0; i < rows.Count && i < row_labels.Count; i++)
      {
        if (!rows[i].InLayout && rows[i].InSurface)
        {
          DrawRow(rows[i], row_labels[i], unset_labels[i]);
        }
      }
    }

    private void DrawRows()
    {
      UIWidgets.SeparatorText("Parameters");
      IReadOnlyList<MaterialRow> rows = MaterialEdit.Rows;
      bool others = false;
      for (int i = 0; i < rows.Count && i < row_labels.Count; i++)
      {
        MaterialRow row = rows[i];
        if (!row.InLayout)
        {
          others |= !row.InSurface;
          continue;
        }
        DrawRow(row, row_labels[i], unset_labels[i]);
      }

      if (!others)
      {
        return;
      }
      /// what the file has that the pipeline's materials do not: kept, and not drawn
      UIWidgets.SeparatorText("Not the pipeline's");
      for (int i = 0; i < rows.Count && i < row_labels.Count; i++)
      {
        if (!rows[i].InLayout && !rows[i].InSurface)
        {
          DrawRow(rows[i], row_labels[i], unset_labels[i]);
        }
      }
    }

    private void DrawRow(MaterialRow row, string label, string unset_label)
    {
      Vec4 value = row.Value;
      bool changed = false;
      UIWidgets.SetNextItemWidth(-150f);
      switch (row.Kind)
      {
        case MaterialValueKind.Float:
        {
          float number = value.X;
          changed = UIWidgets.DragFloat(label, ref number, 0.005f);
          value = new Vec4(number, 0f, 0f, 0f);
          break;
        }

        case MaterialValueKind.Vec2:
        {
          var two = new Vec2(value.X, value.Y);
          changed = UIWidgets.DragFloat2(label, ref two, 0.005f);
          value = new Vec4(two.X, two.Y, 0f, 0f);
          break;
        }

        case MaterialValueKind.Vec3:
        {
          var three = new Vec3(value.X, value.Y, value.Z);
          /// three or four numbers whose name ends in "color" are a colour
          changed = IsColor(row.Name) ? UIWidgets.ColorEdit3(label, ref three) : UIWidgets.DragFloat3(label, ref three, 0.005f);
          value = new Vec4(three.X, three.Y, three.Z, 0f);
          break;
        }

        case MaterialValueKind.Vec4:
        {
          changed = IsColor(row.Name) ? UIWidgets.ColorEdit4(label, ref value) : UIWidgets.DragFloat4(label, ref value, 0.005f);
          break;
        }

        case MaterialValueKind.Int:
        {
          int whole = (int)value.X;
          /// the one whole number that is one of a few words
          if (row.Name == "alpha_mode")
          {
            string[] modes = Enum.GetNames<AlphaMode>();
            if (UIWidgets.BeginCombo(label, whole >= 0 && whole < modes.Length ? modes[whole] : whole.ToString()))
            {
              for (int mode = 0; mode < modes.Length; mode++)
              {
                if (UIWidgets.Selectable(modes[mode], mode == whole))
                {
                  whole = mode;
                  changed = true;
                }
              }
              UIWidgets.EndCombo();
            }
          }
          else
          {
            changed = UIWidgets.DragInt(label, ref whole);
          }
          value = new Vec4(whole, 0f, 0f, 0f);
          break;
        }

        default:
        {
          bool truth = value.X != 0f;
          changed = UIWidgets.Checkbox(label, ref truth);
          value = new Vec4(truth ? 1f : 0f, 0f, 0f, 0f);
          break;
        }
      }

      /// the field, or any of a colour's fields, is being dragged or typed in
      bool held = UIWidgets.IsItemActive();
      if (changed)
      {
        if (stepping && stepping_for != row.Name)
        {
          MaterialEdit.EndStep();
          stepping = false;
        }
        if (!stepping)
        {
          MaterialEdit.BeginStep("Change " + row.Name);
          stepping = true;
          stepping_for = row.Name;
        }
        Say(MaterialEdit.Set(row.Name, row.Kind, value));
      }
      if (stepping && stepping_for == row.Name && !held)
      {
        MaterialEdit.EndStep();
        stepping = false;
      }

      /// a value the material does not say is the pipeline's: it can be said, and unsaid
      if (row.IsSet && (row.InLayout || row.InSurface))
      {
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton(unset_label))
        {
          Say(MaterialEdit.Unset(row.Name));
        }
        if (UIWidgets.IsItemHovered())
        {
          UIWidgets.SetTooltip(row.InSurface ? "Leave it to the shader's file" : "Leave it to the pipeline");
        }
      }
      else if (!row.IsSet)
      {
        UIWidgets.SameLine();
        UIWidgets.TextDisabled(row.InSurface ? "the shader's" : "the pipeline's");
      }
    }

    private static bool IsColor(string name)
    {
      return name.EndsWith("color", StringComparison.OrdinalIgnoreCase) || name.EndsWith("colour", StringComparison.OrdinalIgnoreCase);
    }

    /// a texture is dragged onto its slot from the asset browser
    private void DrawSlots()
    {
      IReadOnlyList<MaterialSlot> slots = MaterialEdit.Slots;
      if (slots.Count == 0)
      {
        return;
      }
      UIWidgets.SeparatorText("Textures");
      for (int i = 0; i < slots.Count && i < slot_labels.Count; i++)
      {
        MaterialSlot slot = slots[i];
        UIWidgets.AlignTextToFramePadding();
        UIWidgets.Text(slot.Name);
        UIWidgets.SameLine(130f);
        UIWidgets.Button(slot_labels[i], -40f);
        if (Widgets.AssetDropTarget(out _, kTextures) is string dropped)
        {
          Say(MaterialEdit.SetTexture(slot.Name, FromTheFile(dropped)));
        }
        if (UIWidgets.IsItemHovered())
        {
          UIWidgets.SetTooltip(slot.InLayout ? "Drag a texture here from the Assets window" : slot.InSurface ? "A picture of the surface shader's own: drag a texture here from the Assets window" : "The pipeline's materials have no such slot: it is kept, and not drawn");
        }
        if (slot.Path.Length > 0)
        {
          UIWidgets.SameLine();
          if (UIWidgets.SmallButton(clear_labels[i]))
          {
            Say(MaterialEdit.SetTexture(slot.Name, ""));
          }
        }
      }
    }

    /// a texture's file as the material's file names it: from where that file is
    private static string FromTheFile(string texture)
    {
      try
      {
        string folder = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(MaterialEdit.File)) ?? "";
        return System.IO.Path.GetRelativePath(folder, System.IO.Path.GetFullPath(texture)).Replace('\\', '/');
      }
      catch (Exception)
      {
        return texture.Replace('\\', '/');
      }
    }

    /// shows why something was not done. true when it was
    private bool Say(string refusal)
    {
      if (refusal.Length == 0)
      {
        return true;
      }
      message = refusal;
      message_left = kMessageSeconds;
      return false;
    }
  }
}
