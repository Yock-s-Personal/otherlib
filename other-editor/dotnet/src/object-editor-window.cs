using System;
using System.Collections.Generic;
using Other.UI;

namespace Other.Editor
{
  /// the selected object: its name, a section for each component it has, its scripts, and a
  ///  way to add a component. the sections and their rows are the inspector's own widgets;
  ///  this window puts them in order and tells the editor what was changed. with several
  ///  objects selected it shows what they all have, and what is changed is changed in each
  [EditorWindow("object-editor", Title = "Object Editor", DefaultWidth = 420f, DefaultHeight = 700f)]
  public class ObjectEditorWindow : UIWindow
  {
    private const int kSearchLength = 64;

    /// the object shown and its name, kept: asking for a name makes a string
    private SceneObject? shown;
    private ulong shown_revision;
    private string name = "";
    /// the transform was shut for an object of the game's UI, and what it is to be made
    ///  the next time it is drawn
    private bool transform_shut;
    private bool? fold_transform;

    private readonly List<ComponentType> components = new();
    private readonly List<SceneObject> one = new();
    private string search = "";
    private int counted = -1;
    private string counted_text = "";

    /// the kinds every selected object has, found again only when the selection or the
    ///  scene is not what it was
    private readonly List<ComponentType> shared = new();
    private ulong shared_selection = ulong.MaxValue;
    private ulong shared_scene = ulong.MaxValue;
    private bool some_have_more;

    protected override void OnRenderBody()
    {
      if (Scene.Revision == 0)
      {
        UIWidgets.TextColored(Theme.Color("core.text_friendly_alert"), "No active scene.");
        return;
      }

      int selected = Selection.Count;
      if (selected > 1)
      {
        DrawSeveral(Selection.Objects);
        return;
      }
      SceneObject? item = selected == 1 ? Selection.Active : null;
      if (item == null || !item.IsAlive)
      {
        UIWidgets.TextColored(Theme.Color("core.text_friendly_alert"), "No object selected.");
        return;
      }

      if (!ReferenceEquals(item, shown))
      {
        /// an object of the game's UI is placed by its rectangle and not by where it is
        ///  in the world: its transform is shut when it is first shown, and opened again
        ///  for the next object that is not
        bool is_ui = UIObjects.IsInCanvas(item);
        if (is_ui != transform_shut)
        {
          fold_transform = !is_ui;
          transform_shut = is_ui;
        }
      }
      if (!ReferenceEquals(item, shown) || SceneView.Revision != shown_revision)
      {
        shown = item;
        shown_revision = SceneView.Revision;
        name = SceneView.Find(item)?.Name ?? item.Name;
      }
      if (Widgets.ObjectHeader(ref name, item.ObjectID) && name.Length > 0)
      {
        using (Edits.Begin("Rename"))
        {
          item.Name = name;
        }
      }
      UIWidgets.Separator();

      ComponentType? scripts = ComponentType.Scripts;
      ComponentType? removed = null;
      ComponentType.On(item, components);
      for (int i = 0; i < components.Count; i++)
      {
        ComponentType type = components[i];
        if (fold_transform.HasValue && type.Name == "Transform")
        {
          Widgets.SetNextComponentSectionOpen(fold_transform.Value);
          fold_transform = null;
        }
        if (Widgets.BeginComponentSection(type, out bool remove))
        {
          /// what the game's UI has beside its rows is one undo step each, made where
          ///  it is drawn
          UIInspector.Notes(item, type.Name);
          if (type.Name == "UI Rectangle")
          {
            UIInspector.AnchorPresets(item);
          }
          /// a value that is dragged changes every frame: it is one undo step once it stops
          bool changed = ReferenceEquals(type, scripts) ? Widgets.Behaviors(item) : Widgets.ComponentFields(item, type);
          if (changed)
          {
            Edits.Changed();
          }
          if (type.Name == "UI Button")
          {
            UIInspector.FunctionPicker(item);
          }
        }
        Widgets.EndComponentSection();
        if (remove)
        {
          removed = type;
        }
      }

      if (removed != null)
      {
        using (Edits.Begin("Remove Component"))
        {
          removed.RemoveFrom(item);
        }
      }

      one.Clear();
      one.Add(item);
      DrawAddComponent(one);
      one.Clear();
    }

    /// several objects: a section for each kind of component every one of them has
    private void DrawSeveral(IReadOnlyList<SceneObject> items)
    {
      if (items.Count != counted)
      {
        counted = items.Count;
        counted_text = $"{items.Count} objects selected.";
      }
      UIWidgets.TextColored(Theme.Color("core.text_bright"), counted_text);
      UIWidgets.TextDisabled("What is changed here is changed in each. A field marked * is not the same in all of them.");
      UIWidgets.Separator();

      /// a transform that was shut for an object of the game's UI is opened again, and
      ///  the object shown next is looked at afresh
      if (transform_shut)
      {
        fold_transform = true;
        transform_shut = false;
      }
      shown = null;

      FindShared(items);
      ComponentType? scripts = ComponentType.Scripts;
      ComponentType? removed = null;
      for (int i = 0; i < shared.Count; i++)
      {
        ComponentType type = shared[i];
        /// what a script holds is edited one object at a time
        if (ReferenceEquals(type, scripts))
        {
          continue;
        }
        if (fold_transform.HasValue && type.Name == "Transform")
        {
          Widgets.SetNextComponentSectionOpen(fold_transform.Value);
          fold_transform = null;
        }
        if (Widgets.BeginComponentSection(type, out bool remove) && Widgets.ComponentFields(items, type))
        {
          Edits.Changed();
        }
        Widgets.EndComponentSection();
        if (remove)
        {
          removed = type;
        }
      }
      if (some_have_more)
      {
        UIWidgets.TextDisabled("Not shown: what only some of them have, and their scripts.");
      }

      if (removed != null)
      {
        using (Edits.Begin("Remove Component"))
        {
          for (int i = 0; i < items.Count; i++)
          {
            removed.RemoveFrom(items[i]);
          }
        }
        shared_selection = ulong.MaxValue;
      }

      DrawAddComponent(items);
    }

    private void FindShared(IReadOnlyList<SceneObject> items)
    {
      ulong selection = Selection.Revision;
      ulong scene = SceneView.Revision;
      if (selection == shared_selection && scene == shared_scene)
      {
        return;
      }
      shared_selection = selection;
      shared_scene = scene;

      shared.Clear();
      some_have_more = false;
      IReadOnlyList<ComponentType> all = ComponentType.All;
      for (int t = 0; t < all.Count; t++)
      {
        int have = 0;
        for (int i = 0; i < items.Count; i++)
        {
          have += all[t].IsOn(items[i]) ? 1 : 0;
        }
        if (have == items.Count)
        {
          shared.Add(all[t]);
        }
        some_have_more |= have > 0 && (have < items.Count || ReferenceEquals(all[t], ComponentType.Scripts));
      }
    }

    private void DrawAddComponent(IReadOnlyList<SceneObject> items)
    {
      if (Widgets.AddComponentButton("Add Component"))
      {
        search = "";
        UIWidgets.OpenPopup("##add-component");
      }

      UIWidgets.SetNextWindowSize(300f, 0f);
      if (!UIWidgets.BeginPopup("##add-component"))
      {
        return;
      }

      if (UIWidgets.IsWindowAppearing())
      {
        UIWidgets.SetKeyboardFocusHere();
      }
      UIWidgets.SetNextItemWidth(UIWidgets.GetContentRegionAvail().X);
      UIWidgets.InputTextWithHint("##search", "search components...", ref search, kSearchLength);
      UIWidgets.Separator();

      if (UIWidgets.BeginChild("##list", 0f, 220f))
      {
        int listed = 0;
        IReadOnlyList<ComponentType> all = ComponentType.All;
        for (int i = 0; i < all.Count; i++)
        {
          ComponentType type = all[i];
          if ((search.Length > 0 && !type.Name.Contains(search, StringComparison.OrdinalIgnoreCase)) || IsOnAll(type, items))
          {
            continue;
          }
          listed++;
          if (UIWidgets.Selectable(type.Name))
          {
            using (Edits.Begin("Add Component"))
            {
              for (int o = 0; o < items.Count; o++)
              {
                /// with what it needs beside it to be drawn
                if (type.AddTo(items[o]))
                {
                  UIObjects.Complete(items[o], type.Name);
                }
              }
            }
            shared_selection = ulong.MaxValue;
            UIWidgets.CloseCurrentPopup();
          }
        }
        if (listed == 0)
        {
          UIWidgets.TextDisabled("no matching components");
        }
      }
      UIWidgets.EndChild();
      UIWidgets.EndPopup();
    }

    private static bool IsOnAll(ComponentType type, IReadOnlyList<SceneObject> items)
    {
      for (int i = 0; i < items.Count; i++)
      {
        if (!type.IsOn(items[i]))
        {
          return false;
        }
      }
      return true;
    }
  }
}
