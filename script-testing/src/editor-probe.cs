using System;
using System.Collections.Generic;
using Other;
using Other.Editor;
using Other.UI;

/// what the suite asks of the editor's C# API. the scene it is asked in has "First" and
///  "Second" at the top and "Under" under "Second". an answer of 1 is yes; anything else
///  is the place of the first thing that was not so. nothing of Other.Editor is in a field
///  here: this assembly is loaded by tests that never load the editor's
public static class EditorProbe
{
  public static int SelectionRoundTrip()
  {
    SceneObject first = SceneObject.Find("First");
    SceneObject second = SceneObject.Find("Second");
    Selection.Clear();
    ulong at_start = Selection.Revision;
    if (Selection.Count != 0 || Selection.Active != null) { return 2; }

    Selection.Set(first);
    if (Selection.Count != 1 || !ReferenceEquals(Selection.Active, first) || Selection.Revision == at_start) { return 3; }
    /// asked again with nothing changed, it is the same list and the same count of changes
    ulong after_set = Selection.Revision;
    if (!ReferenceEquals(Selection.Objects, Selection.Objects) || Selection.Revision != after_set) { return 4; }

    Selection.Add(second);
    if (Selection.Count != 2 || !ReferenceEquals(Selection.Active, second) || !Selection.Contains(first)) { return 5; }
    /// one selected again becomes the active one and is not there twice
    Selection.Add(first);
    if (Selection.Count != 2 || !ReferenceEquals(Selection.Active, first)) { return 6; }

    Selection.Remove(first);
    if (Selection.Count != 1 || Selection.Contains(first) || !ReferenceEquals(Selection.Active, second)) { return 7; }

    Selection.Set(null);
    return Selection.Count == 0 && Selection.Active == null && Selection.Revision != after_set ? 1 : 8;
  }

  public static int SelectSecond()
  {
    Selection.Set(SceneObject.Find("Second"));
    return Selection.Count;
  }

  public static int SelectedCount() { return Selection.Count; }

  public static int AnEditIsOneStep()
  {
    if (Edits.CanUndo || Edits.CanRedo || Edits.HasUnsavedChanges) { return 2; }

    using (Edits.Begin("Rename"))
    {
      SceneObject.Find("First").Name = "Renamed";
    }
    if (!Edits.CanUndo || Edits.UndoName != "Rename" || !Edits.HasUnsavedChanges) { return 3; }

    /// an undo makes every object again: what was held before it is gone
    Edits.Undo();
    if (SceneObject.Find("Renamed") != null || SceneObject.Find("First") == null) { return 4; }
    if (Edits.CanUndo || !Edits.CanRedo) { return 5; }

    Edits.Redo();
    if (SceneObject.Find("Renamed") == null || SceneObject.Find("First") != null) { return 6; }

    /// a block inside a block is part of the one step; a block that changes nothing is none
    using (Edits.Begin("Two things"))
    {
      using (Edits.Begin("inner"))
      {
        SceneObject.Find("Second").AddTag("edited");
      }
      SceneObject.Find("Under").SetParent(null);
    }
    if (Edits.UndoName != "Two things") { return 7; }
    using (Edits.Begin("Nothing")) { }
    if (Edits.UndoName != "Two things") { return 8; }

    Edits.Undo();
    SceneObject under = SceneObject.Find("Under");
    return under != null && under.Parent != null && under.Parent.Name == "Second" && !SceneObject.Find("Second").HasTag("edited") ? 1 : 9;
  }

  /// one frame's worth of "this value is still being changed"
  public static int ChangeFirstsPlace(int x)
  {
    SceneObject.Find("First").Transform.Position = new Vec3(x, 0f, 0f);
    Edits.Changed();
    return Edits.CanUndo ? 1 : 0;
  }

  public static int FirstsPlace() { return (int)MathF.Round(SceneObject.Find("First").Transform.Position.X); }
  public static int Undo() { Edits.Undo(); return Edits.CanRedo ? 1 : 0; }

  public static int ComponentTypes()
  {
    IReadOnlyList<ComponentType> all = ComponentType.All;
    if (all.Count != 21 || all[0].Name != "Transform" || all[0].Removable || all[1].Name != "Scripts" || all[1].Removable) { return 2; }
    /// a kind's id is the id its class has, and the list is the same list each time
    ComponentType transform = ComponentType.Of<Transform>();
    ComponentType light = ComponentType.Of<PointLightComponent>();
    if (!ReferenceEquals(transform, all[0]) || !ReferenceEquals(ComponentType.All, all)) { return 3; }
    if (light == null || light.Name != "Point Light" || !light.Removable) { return 4; }

    SceneObject first = SceneObject.Find("First");
    if (!transform.IsOn(first) || light.IsOn(first)) { return 5; }
    if (!light.AddTo(first) || !light.IsOn(first) || light.AddTo(first)) { return 6; }

    var found = new List<ComponentType>();
    ComponentType.On(first, found);
    if (found.IndexOf(transform) != 0 || found.IndexOf(light) < 1) { return 7; }

    /// what every object keeps is not removed
    if (transform.RemoveFrom(first) || !transform.IsOn(first)) { return 8; }
    if (!light.RemoveFrom(first) || light.IsOn(first) || light.RemoveFrom(first)) { return 9; }
    return ComponentType.Find(12345) == null && !light.AddTo(null) ? 1 : 10;
  }

  public static int PlaybackFollows()
  {
    if (Playback.State != PlaybackState.Stopped) { return 2; }
    Playback.Play();
    if (Playback.State != PlaybackState.Playing) { return 3; }
    Playback.Pause();
    if (Playback.State != PlaybackState.Paused) { return 4; }
    Playback.Play();
    if (Playback.State != PlaybackState.Playing) { return 5; }
    Playback.Stop();
    return Playback.State == PlaybackState.Stopped ? 1 : 6;
  }

  public static int SaveScene() { return EditorScene.Save() ? 1 : 0; }

  private static int ran;

  /// leaves two commands behind, neither with keys or a menu item
  public static int CommandsRun()
  {
    ran = 0;
    bool allowed = false;
    Command count = Commands.Add("probe.count", "Count", () => ran++);
    if (count == null || !ReferenceEquals(Commands.Find("probe.count"), count) || count.Label != "Count" || !count.Chord.IsNone) { return 2; }
    if (!Commands.Run("probe.count") || ran != 1) { return 3; }
    /// a name is one command's, and a name that is none runs nothing
    if (Commands.Add("probe.count", "Again", () => ran += 10) != null || Commands.Run("probe.none") || ran != 1) { return 4; }

    Command gated = Commands.Add("probe.gated", "Gated", () => ran += 100, enabled: () => allowed);
    if (gated.Enabled || Commands.Run("probe.gated") || ran != 1) { return 5; }
    allowed = true;
    if (!gated.Run() || ran != 101) { return 6; }

    Command thrower = Commands.Add("probe.throws", "Throws", () => throw new InvalidOperationException("thrown on purpose"));
    if (thrower.Run()) { return 7; }

    /// keys that are one command's are not given to another
    var keys = new KeyChord(Key.K, KeyMods.Ctrl | KeyMods.Shift);
    Command keyed = Commands.Add("probe.keyed", "Keyed", () => { }, keys);
    Command same = Commands.Add("probe.same-keys", "Same", () => { }, keys);
    if (keyed.Chord.ToString() != "Ctrl+Shift+K" || !same.Chord.IsNone || new KeyChord().ToString() != "") { return 8; }

    thrower.Dispose();
    keyed.Dispose();
    same.Dispose();
    return Commands.Find("probe.throws") == null && Commands.All.Count == 2 ? 1 : 9;
  }

  public static int CommandCount() { return Commands.All.Count; }

  /// the test lists two scenes: "Menu" from menu.oscn, the starting one, and "Level", active
  public static int ProjectScenesListed()
  {
    IReadOnlyList<ProjectScene> scenes = ProjectScenes.All;
    if (scenes.Count != 2) { return 2; }
    if (scenes[0].Name != "Menu" || scenes[0].SceneName != "menu" || scenes[0].IsActive || !scenes[0].IsStarting) { return 3; }
    if (scenes[1].Name != "Level" || scenes[1].SceneName != "Level" || !scenes[1].IsActive || scenes[1].IsStarting) { return 4; }
    /// nothing changed: the same list, not read again
    ulong read = ProjectScenes.Revision;
    if (!ReferenceEquals(ProjectScenes.All[0], scenes[0]) || ProjectScenes.Revision != read) { return 5; }

    ProjectScenes.Activate(scenes[0]);
    return (int)scenes[0].Id;
  }

  public static int ProjectScenesCount() { return ProjectScenes.All.Count; }

  /// an object's place in the tree is the same number after an undo has made it again
  public static int PathKeysOutliveAnUndo()
  {
    SceneViewItem under = SceneView.Find(SceneObject.Find("Under"));
    SceneViewItem second = SceneView.Find(SceneObject.Find("Second"));
    SceneViewItem first = SceneView.Find(SceneObject.Find("First"));
    if (under == null || under.PathKey == 0 || under.PathKey == second.PathKey || first.PathKey == second.PathKey) { return 2; }
    ulong key = under.PathKey;
    ulong id = under.Object.ObjectID;

    using (Edits.Begin("Tag"))
    {
      first.Object.AddTag("edited");
    }
    Edits.Undo();
    SceneViewItem again = SceneView.Find(SceneObject.Find("Under"));
    if (again == null || ReferenceEquals(again, under) || again.Object.ObjectID == id) { return 3; }
    if (again.PathKey != key) { return 4; }

    /// moved somewhere else, or named something else, it is another place
    again.Object.SetParent(null);
    return SceneView.Find(SceneObject.Find("Under")).PathKey != key ? 1 : 5;
  }

  /// with no project open in the suite, a compile has nothing to work on
  public static int CompileHasNoProject()
  {
    if (Compile.Poll() != CompileState.NoProject || Compile.Running || Compile.Result != CompileResult.None) { return 2; }
    if (Compile.Scenes.Count != 0 || Compile.Problems.Count != 0 || Compile.Package.Length != 0 || Compile.StageLabel.Length != 0) { return 3; }
    /// what a name may be is the engine's to say, project or none
    if (Compile.NameProblem("Sandbox Game").Length != 0 || Compile.NameProblem("a/b").Length == 0) { return 4; }
    return Compile.Start("Game", "somewhere", "Main", "", PackageKind.Release, CompileScripts.AsThePackage, out string error) || error.Length == 0 ? 5 : 1;
  }

  private static string picked = "";

  /// asks for a folder; the answer comes on a later frame
  public static int AskForFolder()
  {
    picked = "";
    return Dialogs.PickFolder(folder => picked = folder) ? 1 : 0;
  }

  /// which: 0 for nothing picked, 1 for the folder the suite says was picked
  public static int PickedIs(int which) { return picked == (which == 0 ? "" : "C:/games/café") ? 1 : 0; }

  /// makes a project named "probe-game" in the suite's folder under the temporary one, then
  ///  is refused the same one again and one with a name that will not do
  public static int CreateProject()
  {
    string folder = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "other-editor-services-tests");
    if (!Projects.Create("probe-game", folder, "Someone", "made by the suite", out string error) || error.Length != 0) { return 2; }
    /// the suite has no driver to open it with
    if (!Projects.LastCreated.Replace('\\', '/').EndsWith("probe-game/probe-game.toml") || Projects.OpeningLastCreated) { return 3; }
    if (Projects.Create("probe-game", folder, "", "", out error) || !error.Contains("already exists")) { return 4; }
    return Projects.Create("9 lives", folder, "", "", out error) || !error.Contains("invalid project name") ? 5 : 1;
  }

  public static int SceneViewFollows()
  {
    if (SceneView.SceneName != "Editor Scene") { return 2; }
    IReadOnlyList<SceneViewItem> top = SceneView.Top;
    if (top.Count != 2 || top[0].Name != "First" || top[1].Name != "Second" || SceneView.All.Count != 3) { return 3; }
    SceneViewItem under = top[1].Children[0];
    if (under.Name != "Under" || under.Depth != 1 || !ReferenceEquals(under.Parent, top[1]) || !under.Visible) { return 4; }
    if (!ReferenceEquals(under.Object, SceneObject.Find("Under")) || !ReferenceEquals(SceneView.Find(under.Object), under)) { return 5; }

    /// nothing changed: the same items, not read again
    ulong read = SceneView.Revision;
    if (!ReferenceEquals(SceneView.Top[0], top[0]) || SceneView.Revision != read) { return 6; }
    /// moving an object is not a change to what a list shows
    top[0].Object.Transform.Position = new Vec3(4f, 5f, 6f);
    if (SceneView.Revision != read) { return 7; }

    top[0].Object.Name = "Renamed";
    if (SceneView.Revision == read || SceneView.Top[0].Name != "Renamed") { return 8; }

    under.Object.SetParent(SceneObject.Find("Renamed"));
    under.Object.Visible = false;
    SceneViewItem moved = SceneView.Top[0].Children[0];
    if (moved.Name != "Under" || moved.Visible || SceneView.Top[1].Children.Count != 0) { return 9; }

    SceneObject.Find("Second").Destroy();
    return SceneView.Top.Count == 1 && SceneView.All.Count == 2 ? 1 : 10;
  }

  private static int PlaceOf(IReadOnlyList<AssetCreator> all, AssetCreator one)
  {
    for (int i = 0; i < all.Count; i++)
    {
      if (ReferenceEquals(all[i], one)) { return i; }
    }
    return -1;
  }

  /// what the Asset Browser can make: registered, listed in order, one of a name, asked to
  ///  make, and gone when disposed
  public static int AssetCreatorsAreListedAskedAndGone()
  {
    int before = AssetCreators.All.Count;
    string wrote = "";
    AssetCreator late = AssetCreators.Register("Probe/Late", ".late", file => { wrote = file; return ""; }, 50);
    AssetCreator early = AssetCreators.Register("Probe/Early", ".early", file => "refused", -50);
    AssetCreator beside = AssetCreators.Register("Beside", "", file => "", 50);
    IReadOnlyList<AssetCreator> all = AssetCreators.All;
    if (all.Count != before + 3) { return 2; }
    /// by order, and those of one order as they were registered
    if (PlaceOf(all, early) < 0 || PlaceOf(all, early) > PlaceOf(all, late) || PlaceOf(all, late) > PlaceOf(all, beside)) { return 3; }
    if (late.Menu != "Probe/Late" || late.Label != "Late" || late.Ending != ".late" || late.Order != 50 || beside.Label != "Beside" || !late.Registered) { return 4; }

    /// it is given the whole file, and what it says is why not
    if (late.Make("C:/somewhere", "thing", out string made).Length != 0 || made != "thing.late") { return 5; }
    if (!wrote.Replace('\\', '/').EndsWith("somewhere/thing.late")) { return 6; }
    if (early.Make("C:/somewhere", "thing", out made) != "refused" || !early.Draw()) { return 7; }

    /// one that throws is a refusal, and the editor goes on
    AssetCreator thrower = AssetCreators.Register("Probe/Throws", "", file => throw new InvalidOperationException("the probe's own"));
    if (thrower.Make("C:/somewhere", "thing", out made).Length == 0) { return 8; }

    /// a second of a name is the one of that name while it is there
    AssetCreator second = AssetCreators.Register("Probe/Late", ".later", file => "", 50);
    all = AssetCreators.All;
    if (all.Count != before + 4 || PlaceOf(all, late) >= 0 || PlaceOf(all, second) < 0) { return 9; }
    second.Dispose();
    all = AssetCreators.All;
    if (second.Registered || all.Count != before + 4 || PlaceOf(all, late) < 0) { return 10; }

    late.Dispose();
    early.Dispose();
    beside.Dispose();
    thrower.Dispose();
    return AssetCreators.All.Count == before && !late.Registered ? 1 : 11;
  }

  private static AssetCreator? CreatorOf(string menu)
  {
    foreach (AssetCreator creator in AssetCreators.All)
    {
      if (creator.Menu == menu) { return creator; }
    }
    return null;
  }

  /// what this assembly declares can be made is in the list with no call written, and
  ///  what is declared wrongly is not
  public static int DeclaredAssetCreatorIsListedAndAsked()
  {
    int notes = 0;
    foreach (AssetCreator creator in AssetCreators.All)
    {
      if (creator.Menu == "Probe Declared/Wrong") { return 2; }
      if (creator.Menu == "Probe Declared/Note") { notes++; }
    }
    AssetCreator? note = CreatorOf("Probe Declared/Note");
    if (notes != 1 || note == null) { return 3; }
    if (note.Label != "Note" || note.Ending != ".note" || note.Order != 7 || !note.Registered) { return 4; }

    DeclaredCreators.wrote = "";
    if (note.Make("C:/somewhere", "thing", out string made).Length != 0 || made != "thing.note") { return 5; }
    if (!DeclaredCreators.wrote.Replace('\\', '/').EndsWith("somewhere/thing.note")) { return 6; }
    if (note.Make("C:/somewhere", "refuse", out made) != "refused") { return 7; }
    /// read once: asked again, there is still one
    return CreatorOf("Probe Declared/Note") == note ? 1 : 8;
  }

  public static int LuaAssetCreatorCount()
  {
    int count = 0;
    foreach (AssetCreator creator in AssetCreators.All)
    {
      if (creator.Menu.StartsWith("Probe Lua/")) { count++; }
    }
    return count;
  }

  /// what the test's Lua said can be made: in the list as C#'s own are, and asked
  public static int LuaAssetCreatorIsListedAndAsked()
  {
    AssetCreator? table = CreatorOf("Probe Lua/Table");
    AssetCreator? plain = CreatorOf("Probe Lua/Plain");
    if (table == null || plain == null) { return 2; }
    if (table.Label != "Table" || table.Ending != ".tbl" || table.Order != 3 || !table.Registered) { return 3; }
    if (plain.Ending != "" || plain.Order != 0) { return 4; }
    /// by order, as C#'s are
    IReadOnlyList<AssetCreator> all = AssetCreators.All;
    if (PlaceOf(all, plain) > PlaceOf(all, table)) { return 5; }

    if (table.Make("C:/somewhere", "thing", out string made).Length != 0 || made != "thing.tbl") { return 6; }
    if (table.Make("C:/somewhere", "refuse", out made) != "not that one") { return 7; }
    if (table.Make("C:/somewhere", "false", out made).Length == 0) { return 8; }
    /// one that fails is a refusal, and the editor goes on
    if (table.Make("C:/somewhere", "throw", out made).Length == 0) { return 9; }
    return plain.Make("C:/somewhere", "thing", out made).Length == 0 && made == "thing" ? 1 : 10;
  }

  private static int PlaceOf(List<AssetAction> all, AssetAction one)
  {
    for (int i = 0; i < all.Count; i++)
    {
      if (ReferenceEquals(all[i], one)) { return i; }
    }
    return -1;
  }

  /// what the menu of a file can do: registered for a kind or an ending, listed in order,
  ///  one of a name, run, and gone when disposed
  public static int AssetActionsAreListedRunAndGone()
  {
    const string kName = "probe.thing";
    int before = AssetActions.For(AssetKind.Audio, kName).Count;
    string ran = "";
    AssetAction late = AssetActions.Register(AssetKind.Audio, "Probe/Late", asset => { ran = "late"; return ""; }, 50);
    AssetAction early = AssetActions.Register(".thing", "Probe/Early", asset => "refused", -50);
    AssetAction every = AssetActions.Register("", "Beside", asset => "", 50);
    AssetAction of_fonts = AssetActions.Register(AssetKind.Font, "Probe/Font", asset => "");
    AssetAction of_else = AssetActions.Register(".else", "Probe/Else", asset => "");

    List<AssetAction> all = AssetActions.For(AssetKind.Audio, kName);
    if (all.Count != before + 3) { return 2; }
    /// by order, and those of one order as they were registered
    if (PlaceOf(all, early) < 0 || PlaceOf(all, early) > PlaceOf(all, late) || PlaceOf(all, late) > PlaceOf(all, every)) { return 3; }
    if (late.Menu != "Probe/Late" || late.Label != "Late" || late.Kind != AssetKind.Audio || early.Kind != null || early.Ending != ".thing" || !late.Registered) { return 4; }
    /// an ending is held whatever the case of its letters, and a kind's own are not another's
    if (!early.IsFor(AssetKind.Texture, "A.THING") || late.IsFor(AssetKind.Texture, kName) || PlaceOf(AssetActions.For(AssetKind.Font, "a.ttf"), of_fonts) < 0) { return 5; }

    var file = new Asset();
    if (late.Run(file).Length != 0 || ran != "late") { return 6; }
    if (early.Run(file) != "refused") { return 7; }
    /// one that throws is a refusal, and the editor goes on
    AssetAction thrower = AssetActions.Register("", "Probe/Throws", asset => throw new InvalidOperationException("the probe's own"));
    if (thrower.Run(file).Length == 0) { return 8; }

    /// a second of a name is the one of that name, for the files both are for
    AssetAction second = AssetActions.Register("", "Probe/Late", asset => "");
    all = AssetActions.For(AssetKind.Audio, kName);
    if (PlaceOf(all, late) >= 0 || PlaceOf(all, second) < 0) { return 9; }
    second.Dispose();
    if (second.Registered || PlaceOf(AssetActions.For(AssetKind.Audio, kName), late) < 0) { return 10; }

    late.Dispose();
    early.Dispose();
    every.Dispose();
    of_fonts.Dispose();
    of_else.Dispose();
    thrower.Dispose();
    return AssetActions.For(AssetKind.Audio, kName).Count == before && !late.Registered ? 1 : 11;
  }

  /// what this assembly declares can be done to a file is in that file's menu with no call
  ///  written, and what is declared wrongly is not
  public static int DeclaredAssetActionIsListedAndRun()
  {
    AssetAction? roll = null;
    int rolls = 0;
    foreach (AssetAction action in AssetActions.For(AssetKind.Other, "table.rolls"))
    {
      if (action.Menu == "Probe Declared/Wrong" || action.Menu == "Probe Declared/Scene") { return 2; }
      if (action.Menu == "Probe Declared/Roll")
      {
        roll = action;
        rolls++;
      }
    }
    if (rolls != 1 || roll == null) { return 3; }
    if (roll.Label != "Roll" || roll.Kind != null || roll.Ending != ".rolls" || roll.Order != 7 || !roll.Registered) { return 4; }

    /// one that says a kind is for that kind
    bool on_scenes = false;
    foreach (AssetAction action in AssetActions.For(AssetKind.Scene, "cave.oscn"))
    {
      if (action.Menu == "Probe Declared/Roll" || action.Menu == "Probe Declared/Wrong") { return 5; }
      on_scenes |= action.Menu == "Probe Declared/Scene" && action.Kind == AssetKind.Scene;
    }
    if (!on_scenes) { return 6; }

    DeclaredActions.ran = 0;
    return roll.Run(new Asset()).Length == 0 && DeclaredActions.ran == 1 ? 1 : 7;
  }
}

/// what this assembly declares the editor can make in a folder: found with no call written
public static class DeclaredCreators
{
  public static string wrote = "";

  [AssetCreateMenu("Probe Declared/Note", Ending = ".note", Order = 7)]
  private static string MakeNote(string file)
  {
    wrote = file;
    return file.Contains("refuse") ? "refused" : "";
  }

  /// declared but not a method that can be asked: it is passed over with an error
  [AssetCreateMenu("Probe Declared/Wrong")]
  private static void NotOne(string file)
  {
  }
}

/// what this assembly declares the editor can do to a file: found with no call written
public static class DeclaredActions
{
  public static int ran;

  [AssetActionMenu("Probe Declared/Roll", Ending = ".rolls", Order = 7)]
  private static string Roll(Asset asset)
  {
    ran++;
    return "";
  }

  [AssetActionMenu("Probe Declared/Scene", Kind = AssetKind.Scene)]
  private static string OnScene(Asset asset)
  {
    return "";
  }

  /// declared but not a method that can be asked: it is passed over with an error
  [AssetActionMenu("Probe Declared/Wrong")]
  private static void NotOne(Asset asset)
  {
  }
}
