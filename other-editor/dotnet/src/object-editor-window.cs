using System;
using System.Collections.Generic;
using System.Text.RegularExpressions;
using Other.Core;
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
    private const int kTagLength = 64;
    private const int kTagsToALine = 3;

    /// the object shown and its name, kept: asking for a name makes a string
    private SceneObject? shown;
    private ulong shown_revision;
    private string name = "";
    /// the transform was shut for an object of the game's UI, and what it is to be made
    ///  the next time it is drawn
    private bool transform_shut;
    private bool? fold_transform;

    /// the tags of the object shown, and the button each is, kept until the scene or the
    ///  object is not what it was
    private string[] tags = Array.Empty<string>();
    private string[] tag_buttons = Array.Empty<string>();
    private ulong tags_of;
    private ulong tags_revision = ulong.MaxValue;
    /// what the list of tags to add offers, read when it is opened
    private TagInfo[] known_tags = Array.Empty<TagInfo>();
    private string new_tag = "";

    /// what the object shown is to a prefab is the whole instance compared with its
    ///  prefab: asked again a moment after something here changed it, and otherwise now
    ///  and then, for what another window or an undo changed
    private const float kPrefabAskSeconds = 0.25f;
    private const float kPrefabAskAnyway = 1f;
    private bool prefab_stale;
    private PrefabState prefab = PrefabState.None;
    private ulong prefab_of;
    private ulong prefab_revision = ulong.MaxValue;
    private float prefab_asked;
    private string prefab_line = "";
    private string prefab_message = "";
    /// the fields of each component of the object shown that are not as the prefab has
    ///  them, by the component's name, and the components the prefab does not have
    private readonly Dictionary<string, List<string>> differing = new();
    private readonly HashSet<string> added = new();
    /// the row whose menu is open: its component and its field
    private string menu_component = "";
    private string menu_field = "";
    private string menu_title = "";
    private bool open_field_menu;
    /// what a menu or a button asked for, done once the rows are drawn
    private enum PrefabAct
    {
      None,
      PutBack,
      Write,
      CutLoose,
      Select,
    }
    private PrefabAct prefab_act;
    private string act_component = "";
    private string act_field = "";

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
      bool active = item.Active;
      if (UIWidgets.Checkbox("Active", ref active))
      {
        using (Edits.Begin(active ? "Switch on" : "Switch off"))
        {
          item.Active = active;
        }
      }
      if (active && !item.ActiveInScene)
      {
        UIWidgets.SameLine();
        UIWidgets.TextDisabled("off: something above it is switched off");
      }
      DrawTags(item);
      ReadPrefab(item);
      DrawPrefab(item);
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
        bool is_added = added.Contains(type.Name);
        differing.TryGetValue(type.Name, out List<string>? marked);
        bool is_scripts = ReferenceEquals(type, scripts);
        if (is_scripts)
        {
          /// its heading and its rows are one place to drop a script's file on
          UIWidgets.BeginGroup();
        }
        bool open = Widgets.BeginComponentSection(type, out bool remove);
        /// a component with something the prefab's does not have: a menu on its heading
        if ((marked != null || is_added) && UIWidgets.BeginPopupContextItem("##prefab-component"))
        {
          UIWidgets.TextDisabled(is_added ? $"{type.Name}: not in the prefab" : $"{type.Name}: {marked!.Count} not as the prefab has");
          UIWidgets.Separator();
          if (UIWidgets.MenuItem(is_added ? "Take it off, as the prefab is" : "Put back all of it"))
          {
            AskPrefab(PrefabAct.PutBack, type.Name, "");
          }
          if (UIWidgets.MenuItem("Write all of it into the prefab"))
          {
            AskPrefab(PrefabAct.Write, type.Name, "");
          }
          UIWidgets.EndPopup();
        }
        if (open)
        {
          if (is_added)
          {
            UIWidgets.TextColored(Widgets.MarkedColor, "Not in the prefab: right-click its heading.");
          }
          Widgets.MarkedFields = marked;
          /// what the game's UI has beside its rows is one undo step each, made where
          ///  it is drawn
          UIInspector.Notes(item, type.Name);
          if (type.Name == "UI Rectangle")
          {
            UIInspector.AnchorPresets(item);
          }
          /// a value that is dragged changes every frame: it is one undo step once it stops
          bool changed = is_scripts ? Widgets.Behaviors(item) : Widgets.ComponentFields(item, type);
          Widgets.MarkedFields = null;
          if (is_scripts)
          {
            if (drop_note.Length > 0 && drop_noted_on == item.ObjectID)
            {
              UIWidgets.TextWrapped(drop_note);
            }
            /// under the behaviours it has, where one is looked for
            one.Clear();
            one.Add(item);
            DrawAddBehavior(one);
            one.Clear();
          }
          if (Widgets.MarkedFieldClicked != null)
          {
            menu_component = type.Name;
            menu_field = Widgets.MarkedFieldClicked;
            menu_title = $"{type.Name}: {Widgets.MarkedFieldLabel}";
            Widgets.MarkedFieldClicked = null;
            open_field_menu = true;
          }
          if (changed)
          {
            Edits.Changed();
            /// what differs is asked again soon after a change
            prefab_stale = true;
          }
          if (type.Name == "UI Button")
          {
            UIInspector.FunctionPicker(item);
          }
        }
        Widgets.EndComponentSection();
        if (is_scripts)
        {
          UIWidgets.EndGroup();
          if (Widgets.AssetDropTarget(out _, AssetKind.ScriptFile) is string dropped)
          {
            DropScript(item, dropped);
          }
        }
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

      DrawFieldMenu();
      DoPrefab(item);
    }

    /// what the object is to a prefab, read again when the scene or the object is not
    ///  what it was and a moment has gone by
    private void ReadPrefab(SceneObject item)
    {
      prefab_asked += Time.UnscaledDeltaTime;
      ulong revision = SceneView.Revision;
      bool another = item.ObjectID != prefab_of;
      prefab_stale |= revision != prefab_revision;
      /// an object of no prefab is asked about only when the scene is not what it was
      bool due = prefab_stale ? prefab_asked >= kPrefabAskSeconds : prefab.Part != PrefabPart.None && prefab_asked >= kPrefabAskAnyway;
      if (!another && !due)
      {
        return;
      }
      prefab_of = item.ObjectID;
      prefab_revision = revision;
      prefab_asked = 0f;
      prefab_stale = false;
      if (another)
      {
        prefab_message = "";
      }
      prefab = Prefabs.Of(item);

      differing.Clear();
      added.Clear();
      if (prefab.Part == PrefabPart.None)
      {
        prefab_line = "";
        return;
      }
      int of_this = 0;
      PrefabDifference[] all = prefab.Differences;
      for (int i = 0; i < all.Length; i++)
      {
        if (all[i].Object != item.ObjectID)
        {
          continue;
        }
        of_this++;
        if (all[i].Added)
        {
          added.Add(all[i].Component);
        }
        else if (all[i].Component.Length > 0)
        {
          if (!differing.TryGetValue(all[i].Component, out List<string>? fields))
          {
            fields = new List<string>();
            differing[all[i].Component] = fields;
          }
          fields.Add(all[i].Field);
        }
      }
      string name = System.IO.Path.GetFileNameWithoutExtension(prefab.Prefab);
      string what = prefab.Part == PrefabPart.Top ? $"Prefab: {name}" : $"Part of prefab: {name}";
      if (!prefab.Readable)
      {
        prefab_line = $"{what}  (its file cannot be read)";
      }
      else if (!prefab.SameShape)
      {
        prefab_line = $"{what}  (not its shape any more: cut loose on save)";
      }
      else if (all.Length == 0)
      {
        prefab_line = $"{what}  (as the prefab is)";
      }
      else
      {
        prefab_line = $"{what}  ({of_this} here, {all.Length} in all not as the prefab is)";
      }
    }

    /// a line that says which prefab the object is of, and what can be done with the
    ///  whole instance
    private void DrawPrefab(SceneObject item)
    {
      if (prefab.Part == PrefabPart.None)
      {
        return;
      }
      UIWidgets.TextColored(Widgets.MarkedColor, prefab_line);
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip(prefab.Prefab);
      }
      bool can = prefab.Readable && prefab.SameShape && Playback.State == PlaybackState.Stopped;
      UIWidgets.BeginDisabled(!can || prefab.Differences.Length == 0);
      if (UIWidgets.SmallButton("Put All Back"))
      {
        AskPrefab(PrefabAct.PutBack, "", "");
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip("Everything of this instance is as the prefab has it again. Where it is stays.");
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!can);
      if (UIWidgets.SmallButton("Write All"))
      {
        AskPrefab(PrefabAct.Write, "", "");
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip("The prefab's file is written from this instance, with what was added under it. Every other instance changes with it. This is not undone.");
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      if (UIWidgets.SmallButton("Cut Loose"))
      {
        AskPrefab(PrefabAct.CutLoose, "", "");
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip("These are plain objects from here on: the prefab no longer changes them.");
      }
      if (prefab.Part == PrefabPart.Part)
      {
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton("Select Top"))
        {
          AskPrefab(PrefabAct.Select, "", "");
        }
      }
      if (prefab_message.Length > 0)
      {
        UIWidgets.TextDisabled(prefab_message);
      }
    }

    private void AskPrefab(PrefabAct what, string component, string field)
    {
      prefab_act = what;
      act_component = component;
      act_field = field;
    }

    /// the menu of a row that is not as the prefab has it
    private void DrawFieldMenu()
    {
      if (open_field_menu)
      {
        open_field_menu = false;
        UIWidgets.OpenPopup("##prefab-field");
      }
      if (!UIWidgets.BeginPopup("##prefab-field"))
      {
        return;
      }
      UIWidgets.TextDisabled(menu_title);
      UIWidgets.Separator();
      if (UIWidgets.MenuItem("Put back"))
      {
        AskPrefab(PrefabAct.PutBack, menu_component, menu_field);
      }
      if (UIWidgets.MenuItem("Write into the prefab"))
      {
        AskPrefab(PrefabAct.Write, menu_component, menu_field);
      }
      UIWidgets.EndPopup();
    }

    /// what was asked for, once every row is drawn: the scene's objects are made again
    ///  by most of these, and a row drawn after would be of an object that is gone
    private void DoPrefab(SceneObject item)
    {
      PrefabAct what = prefab_act;
      prefab_act = PrefabAct.None;
      if (what == PrefabAct.None || !item.IsAlive)
      {
        return;
      }
      switch (what)
      {
        case PrefabAct.PutBack:
          prefab_message = Prefabs.PutBack(item, act_component, act_field);
          break;

        case PrefabAct.Write:
          prefab_message = Prefabs.WriteIntoPrefab(item, act_component, act_field);
          if (prefab_message.Length == 0)
          {
            Assets.Refresh();
          }
          break;

        case PrefabAct.CutLoose:
          Prefabs.CutLoose(item);
          prefab_message = "";
          break;

        case PrefabAct.Select:
          if (prefab.Top != null && prefab.Top.IsAlive)
          {
            Selection.Set(prefab.Top);
          }
          break;

        default:
          break;
      }
      /// asked again at once: it is not what it was
      prefab_of = 0;
      shown = null;
    }

    /// the object's tags in a row, each a button that takes it off, and a button that
    ///  opens the list of tags there are to add
    private void DrawTags(SceneObject item)
    {
      ulong revision = Scene.Revision;
      if (item.ObjectID != tags_of || revision != tags_revision)
      {
        tags_of = item.ObjectID;
        tags_revision = revision;
        tags = Scene.ObjectTags(item.ObjectID);
        tag_buttons = new string[tags.Length];
        for (int i = 0; i < tags.Length; i++)
        {
          tag_buttons[i] = tags[i] + " x";
        }
      }

      UIWidgets.TextDisabled("Tags");
      string? taken_off = null;
      for (int i = 0; i < tags.Length; i++)
      {
        /// a few to a line: a row of many would run off the window
        if (i % kTagsToALine != 0 || i == 0)
        {
          UIWidgets.SameLine();
        }
        if (UIWidgets.SmallButton(tag_buttons[i]))
        {
          taken_off = tags[i];
        }
        if (UIWidgets.IsItemHovered())
        {
          UIWidgets.SetTooltip("Click to take this tag off.");
        }
      }
      UIWidgets.SameLine();
      if (UIWidgets.SmallButton("+ Tag"))
      {
        new_tag = "";
        known_tags = Scene.KnownTags;
        UIWidgets.OpenPopup("##add-tag");
      }

      if (taken_off != null)
      {
        using (Edits.Begin("Remove Tag"))
        {
          item.RemoveTag(taken_off);
        }
      }
      DrawAddTag(item);
    }

    /// the list a tag is added from: one typed, or one of those the engine knows and the
    ///  scene uses. one that cannot be added is shown with why; one that only one object
    ///  can have, and another has, is offered as a move
    private void DrawAddTag(SceneObject item)
    {
      UIWidgets.SetNextWindowSize(380f, 0f);
      if (!UIWidgets.BeginPopup("##add-tag"))
      {
        return;
      }

      UIWidgets.SetNextItemWidth(250f);
      UIWidgets.InputTextWithHint("##new-tag", "a tag of your own...", ref new_tag, kTagLength);
      string typed = new_tag.Trim();
      string why_not = "";
      bool can = typed.Length > 0 && Scene.CanTagObject(item.ObjectID, typed, out why_not) == TagAnswer.Yes;
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!can);
      if (UIWidgets.SmallButton("Add"))
      {
        using (Edits.Begin("Add Tag"))
        {
          item.AddTag(typed);
        }
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndDisabled();
      if (typed.Length > 0 && !can)
      {
        UIWidgets.TextDisabled(why_not);
      }
      UIWidgets.Separator();

      for (int i = 0; i < known_tags.Length; i++)
      {
        TagInfo known = known_tags[i];
        TagAnswer answer = Scene.CanTagObject(item.ObjectID, known.Name, out string why);
        if (answer == TagAnswer.HasIt)
        {
          continue;
        }

        SceneObject? has_it = answer == TagAnswer.TooMany && known.Most == 1 ? SceneObject.FindWithTag(known.Name) : null;
        if (answer == TagAnswer.Yes)
        {
          if (UIWidgets.Selectable(known.Name))
          {
            using (Edits.Begin("Add Tag"))
            {
              item.AddTag(known.Name);
            }
            UIWidgets.CloseCurrentPopup();
          }
        }
        else if (has_it != null)
        {
          /// what one object has and only one can: taken from it and put here, as one step
          if (UIWidgets.Selectable($"{known.Name}  (moves it from '{has_it.Name}')"))
          {
            using (Edits.Begin("Move Tag"))
            {
              has_it.RemoveTag(known.Name);
              if (!item.AddTag(known.Name))
              {
                has_it.AddTag(known.Name);
              }
            }
            UIWidgets.CloseCurrentPopup();
          }
        }
        else
        {
          UIWidgets.TextDisabled($"{known.Name}: {why}");
        }
        if (known.Says.Length > 0 && UIWidgets.IsItemHovered())
        {
          UIWidgets.SetTooltip(known.Says);
        }
      }
      UIWidgets.EndPopup();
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
      /// several objects have no Scripts section drawn: the button is here for them
      DrawAddBehavior(items);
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

    private static readonly Regex kClassNamed = new(@"\bclass\s+([A-Za-z_][A-Za-z0-9_]*)");
    private static readonly Regex kLuaNamed = new(@"Other\s*[.:]\s*Behavior\s*\(\s*[""']([^""']+)[""']");

    /// why the last file dropped on the Scripts section put no behaviour on the object,
    ///  shown there until another is dropped
    private string drop_note = "";
    private ulong drop_noted_on;

    /// the behaviour a script's file is, of those the project has: for C# a class the file
    ///  declares, the one of the file's own name before another; for Lua the name the file
    ///  gives Other.Behavior, or the file's own. null with why when it is none
    private static BehaviorName? BehaviorOf(string file, out string why)
    {
      string shown = System.IO.Path.GetFileName(file);
      string own = System.IO.Path.GetFileNameWithoutExtension(file);
      bool lua = file.EndsWith(".lua", StringComparison.OrdinalIgnoreCase);
      string text;
      try
      {
        text = System.IO.File.ReadAllText(file);
      }
      catch (Exception)
      {
        why = $"{shown} could not be read.";
        return null;
      }

      var said = new List<string>();
      if (lua)
      {
        Match named = kLuaNamed.Match(text);
        said.Add(named.Success ? named.Groups[1].Value : own);
      }
      else
      {
        foreach (Match declared in kClassNamed.Matches(text))
        {
          /// the class of the file's name is looked for first
          if (declared.Groups[1].Value == own)
          {
            said.Insert(0, own);
          }
          else
          {
            said.Add(declared.Groups[1].Value);
          }
        }
      }

      List<BehaviorName> all = BehaviorNames.All();
      foreach (string name in said)
      {
        foreach (BehaviorName behavior in all)
        {
          /// a C# class is known by its full name, and a file says its short one
          if (behavior.Lua == lua && (behavior.Name == name || (!lua && behavior.Name.EndsWith("." + name, StringComparison.Ordinal))))
          {
            why = "";
            return behavior;
          }
        }
      }
      why = lua ? $"{shown} is not a behavior of the project: its folder is not one the project file names in lua-behaviors, or it did not load."
                : $"{shown} has no behavior the project has built: no class in it is a SceneBehavior, or the scripts did not build.";
      return null;
    }

    private void DropScript(SceneObject item, string file)
    {
      drop_noted_on = item.ObjectID;
      BehaviorName? found = BehaviorOf(file, out drop_note);
      if (!found.HasValue)
      {
        return;
      }
      using (Edits.Begin("Add Behavior"))
      {
        BehaviorNames.AddTo(item, found.Value.Written);
      }
      prefab_stale = true;
    }

    /// the behaviours the project has, in C# and in Lua, read when the list is opened
    private List<BehaviorName> behaviors_listed = new();

    private void DrawAddBehavior(IReadOnlyList<SceneObject> items)
    {
      if (Widgets.AddComponentButton("Add Behavior"))
      {
        search = "";
        behaviors_listed = BehaviorNames.All();
        UIWidgets.OpenPopup("##add-behavior");
      }

      UIWidgets.SetNextWindowSize(300f, 0f);
      if (!UIWidgets.BeginPopup("##add-behavior"))
      {
        return;
      }

      if (UIWidgets.IsWindowAppearing())
      {
        UIWidgets.SetKeyboardFocusHere();
      }
      UIWidgets.SetNextItemWidth(UIWidgets.GetContentRegionAvail().X);
      UIWidgets.InputTextWithHint("##search", "search behaviors...", ref search, kSearchLength);
      UIWidgets.Separator();

      if (UIWidgets.BeginChild("##list", 0f, 220f))
      {
        int listed = 0;
        for (int i = 0; i < behaviors_listed.Count; i++)
        {
          BehaviorName behavior = behaviors_listed[i];
          if (search.Length > 0 && !behavior.Name.Contains(search, StringComparison.OrdinalIgnoreCase))
          {
            continue;
          }
          listed++;
          UIWidgets.PushID(i);
          bool chosen = UIWidgets.Selectable(behavior.Name);
          UIWidgets.SameLine();
          UIWidgets.TextDisabled(behavior.Language);
          UIWidgets.PopID();
          if (chosen)
          {
            using (Edits.Begin("Add Behavior"))
            {
              for (int o = 0; o < items.Count; o++)
              {
                BehaviorNames.AddTo(items[o], behavior.Written);
              }
            }
            shared_selection = ulong.MaxValue;
            UIWidgets.CloseCurrentPopup();
          }
        }
        if (listed == 0)
        {
          UIWidgets.TextDisabled(behaviors_listed.Count == 0 ? "the project has no behaviors" : "no matching behaviors");
        }
      }
      UIWidgets.EndChild();
      UIWidgets.EndPopup();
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
