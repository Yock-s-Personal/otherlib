using System;
using System.Collections.Generic;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// the project's scenes as nodes and the ways between them as links. a link is drawn
  ///  from one scene's "out" to another's "in"; what is selected is edited in the panel at
  ///  the side. every change is written to the project file as it is made
  [EditorWindow("scene-graph-editor", Title = "Scene Graph", DefaultWidth = 1040f, DefaultHeight = 600f)]
  public class SceneGraphWindow : UIWindow
  {
    private const float kPanelWidth = 340f;
    private const float kMessageSeconds = 6f;
    /// ImGui's "this window or any window inside it"
    private const int kThisWindowAndItsChildren = 3;

    private static readonly Vec4 kStartingHeader = new(0.16f, 0.42f, 0.24f, 1f);
    private static readonly Vec4 kFailedHeader = new(0.50f, 0.18f, 0.16f, 1f);
    private static readonly Vec4 kMissing = new(0.95f, 0.45f, 0.40f, 1f);
    private static readonly Vec4 kProblem = new(0.95f, 0.75f, 0.35f, 1f);
    private static readonly string[] kLanguageNames = { "C#", "Lua", "OCMD" };
    /// the kinds of asset the graph takes when one is dropped on it
    private static readonly AssetKind[] kSceneFiles = { AssetKind.Scene };

    private readonly NodeCanvas canvas = new("scene-graph");
    private readonly Dictionary<ulong, string> scene_of_node = new();
    private readonly Dictionary<ulong, string> scene_of_pin = new();
    private readonly List<Command> commands = new();

    private bool placed;
    private ulong placed_revision;
    /// a person asked for the graph to be laid out: where it puts the nodes is theirs
    private bool arrange_asked;

    /// what the panel showed last, so that what is typed in it is for one thing
    private string name_buffer = "";
    private string name_buffer_for = "";

    /// the functions a list can be given, read when its picker opens
    private readonly List<string>[] known = { new(), new(), new() };
    private string typed_name = "";
    private FunctionLanguage typed_language = FunctionLanguage.Lua;

    private string message = "";
    private float message_left;

    private CanvasContext? context;

    /// the part of the panel a scene is added in, and what is typed there
    private bool adding;
    private string add_name = "";
    private string add_file = "";
    /// where on the canvas the scene that is added goes, when it was asked for at a place
    private Vec2? add_at;

    protected override void OnInitialize()
    {
      canvas.SetOption(CanvasOption.OneLinkPerInput, false);
      canvas.SetOption(CanvasOption.DetachLinksFromInputs, false);

      /// what the window does to what is selected in it, as commands: a key can be bound
      ///  to each, and Lua can run each by its name
      Add("scene-graph.arrange", "Arrange the Scene Graph", Arrange, () => SceneGraph.HasProject);
      Add("scene-graph.show-all", "Show the Whole Scene Graph", () => canvas.ShowEverything(), () => SceneGraph.HasProject);
      Add("scene-graph.remove-selected", "Remove the Selected Scenes and Transitions", RemoveSelected, () => canvas.SelectedLinks().Count > 0 || canvas.SelectedNodes().Count > 0);
      Add("scene-graph.add-scene", "Add a Scene to the Project", () => { adding = true; add_at = null; Open(); }, () => SceneGraph.HasProject);
      Add("scene-graph.make-starting", "Make the Selected Scene the Starting Scene", () => { if (SelectedScene() is GraphScene scene) { Say(SceneGraph.SetStartingScene(scene.Name)); } },
          () => SelectedScene() is GraphScene scene && !scene.IsStarting);
      Add("scene-graph.toggle-load-when-asked", "Load the Selected Transition's Scene Only When Asked, or With Its Scene",
          () => { if (SelectedTransition() is GraphTransition edge) { Say(SceneGraph.SetLoadWhenAsked(edge.From.Name, edge.To.Name, !edge.LoadWhenAsked)); } }, () => SelectedTransition() != null);
      Add("scene-graph.open-scene", "Open the Selected Scene in the Editor", () => { if (SelectedScene() is GraphScene scene) { Open(scene); } }, () => SelectedScene() != null);
    }

    protected override void OnShutdown()
    {
      foreach (Command command in commands)
      {
        command.Dispose();
      }
      commands.Clear();
    }

    private void Add(string name, string label, Action run, Func<bool> enabled)
    {
      Command? command = Commands.Add(name, label, run, enabled: enabled);
      if (command != null)
      {
        commands.Add(command);
      }
    }

    private static ulong NodeOf(string scene_name) => Fnv.Hash("scene-graph-node:" + scene_name);

    protected override void OnRenderBody()
    {
      SceneGraph.Follow();
      if (!SceneGraph.HasProject)
      {
        UIWidgets.TextDisabled("No project is open.");
        return;
      }

      /// Ctrl+Z and Ctrl+Y are the graph's while this window is the one in front
      if (UIWidgets.IsWindowFocused(kThisWindowAndItsChildren))
      {
        EditFocus.Claim(SceneGraph.History);
      }

      DrawToolbar();

      Vec2 available = UIWidgets.GetContentRegionAvail();
      float footer = UIWidgets.CalcTextSize("M").Y + 8f;
      float height = MathF.Max(120f, available.Y - footer);
      /// in a narrow window the panel gives way: the graph keeps the larger part
      float panel_width = MathF.Min(kPanelWidth, MathF.Max(160f, available.X * 0.4f));
      float canvas_width = MathF.Max(160f, available.X - panel_width - 8f);

      DrawCanvas(new Vec2(canvas_width, height));
      UIWidgets.SameLine();
      if (UIWidgets.BeginChild("scene-graph-panel", panel_width, height, ChildFlags.Borders))
      {
        DrawPanel();
      }
      UIWidgets.EndChild();

      if (message_left > 0f)
      {
        message_left -= Time.UnscaledDeltaTime;
        UIWidgets.TextColored(kProblem, message);
      }
      else
      {
        UIWidgets.TextDisabled($"{SceneGraph.Scenes.Count} scenes, {SceneGraph.Transitions.Count} transitions. Drag from a scene's 'out' to another's 'in' to make a way between them.");
      }
    }

    private void DrawToolbar()
    {
      if (UIWidgets.Button("Arrange"))
      {
        Arrange();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Show All"))
      {
        canvas.ShowEverything();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Add Scene"))
      {
        adding = !adding;
        add_at = null;
      }
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!SceneGraph.History.CanUndo);
      if (UIWidgets.Button("Undo"))
      {
        SceneGraph.History.Undo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!SceneGraph.History.CanRedo);
      if (UIWidgets.Button("Redo"))
      {
        SceneGraph.History.Redo();
      }
      UIWidgets.EndDisabled();
      if (SceneGraph.Problems.Count > 0)
      {
        UIWidgets.SameLine();
        UIWidgets.TextColored(kProblem, $"The project file has {SceneGraph.Problems.Count} thing(s) wrong in its scene graph: see the panel.");
      }
    }

    private void Arrange()
    {
      arrange_asked = true;
      canvas.Arrange();
    }

    private void DrawCanvas(Vec2 size)
    {
      /// the nodes are put where the editor's file for the project has them, each time
      ///  that may have changed. a graph with no places is laid out by the canvas
      ulong revision = SceneGraph.Revision;
      if (!placed || revision != placed_revision)
      {
        placed = true;
        placed_revision = revision;
        foreach (GraphScene scene in SceneGraph.Scenes)
        {
          if (SceneGraph.TryGetPlace(scene.Name, out Vec2 place))
          {
            canvas.SetNodePosition(NodeOf(scene.Name), place);
          }
        }
      }

      scene_of_node.Clear();
      scene_of_pin.Clear();
      canvas.Begin(size);
      foreach (GraphScene scene in SceneGraph.Scenes)
      {
        ulong node = NodeOf(scene.Name);
        scene_of_node[node] = scene.Name;
        canvas.BeginNode(node, TitleOf(scene), scene.LoadState == SceneLoadState.Failed ? kFailedHeader : scene.IsStarting ? kStartingHeader : null);
        scene_of_pin[canvas.InputPin("in")] = scene.Name;
        scene_of_pin[canvas.OutputPin("out")] = scene.Name;
        canvas.EndNode();
      }
      foreach (GraphTransition edge in SceneGraph.Transitions)
      {
        /// a way to a scene that waits to be asked for is drawn in dashes
        canvas.Link(LinkOf(edge), edge.LoadWhenAsked ? LinkLook.Arrow | LinkLook.Dashed : LinkLook.Arrow);
      }
      canvas.End();
      /// a scene's file dragged here from the asset browser is added to the project
      if (Widgets.AssetDropTarget(out _, kSceneFiles) is string dropped)
      {
        string dropped_name = System.IO.Path.GetFileNameWithoutExtension(dropped);
        Added(dropped_name, SceneGraph.AddScene(dropped_name, dropped));
      }

      foreach (CanvasLink asked in canvas.LinksAsked)
      {
        if (scene_of_pin.TryGetValue(asked.From, out string? from) && scene_of_pin.TryGetValue(asked.To, out string? to) && Say(SceneGraph.AddTransition(from, to)))
        {
          canvas.SelectLink(asked);
        }
      }
      if (canvas.LinksUnwanted.Count > 0 || canvas.NodesUnwanted.Count > 0)
      {
        Remove(canvas.LinksUnwanted, canvas.NodesUnwanted);
      }
      if (canvas.NodeOpened is ulong opened && scene_of_node.TryGetValue(opened, out string? opened_name) && SceneGraph.FindScene(opened_name) is GraphScene opened_scene)
      {
        Open(opened_scene);
      }
      if (canvas.ContextAsked is CanvasContext asked_context)
      {
        context = asked_context;
        UIWidgets.OpenPopup("scene-graph-context");
      }
      DrawContextMenu();

      /// where the nodes are is said back: a person's move, or their asking for the graph
      ///  to be laid out, is kept and can be undone; the canvas laying it out by itself
      ///  is only known
      if (canvas.NodesMoved.Count > 0)
      {
        KeepPlaces("Move Scene", true);
      }
      else if (canvas.Arranged)
      {
        KeepPlaces("Arrange", arrange_asked);
        arrange_asked = false;
      }
    }

    /// a node says in its title what is true of its scene: a node is as wide as its title
    private static string TitleOf(GraphScene scene)
    {
      string state = scene.LoadState switch
      {
        SceneLoadState.Loaded => scene.IsActive ? "open" : "",
        SceneLoadState.Loading => "loading",
        SceneLoadState.Failed => "failed to load",
        _ => "not loaded",
      };
      if (scene.IsStarting)
      {
        state = state.Length == 0 ? "start" : "start, " + state;
      }
      return state.Length == 0 ? scene.Name : $"{scene.Name}  ({state})";
    }

    private static CanvasLink LinkOf(GraphTransition edge)
    {
      return new CanvasLink(NodeCanvas.PinId(NodeOf(edge.From.Name), "out", PinDirection.Output), NodeCanvas.PinId(NodeOf(edge.To.Name), "in", PinDirection.Input));
    }

    private void KeepPlaces(string step, bool recorded)
    {
      SceneGraph.BeginPlaces();
      foreach (GraphScene scene in SceneGraph.Scenes)
      {
        if (canvas.NodePosition(NodeOf(scene.Name)) is Vec2 place)
        {
          SceneGraph.SetPlace(scene.Name, place);
        }
      }
      SceneGraph.EndPlaces(step, recorded);
      /// they are where the canvas has them already
      placed_revision = SceneGraph.Revision;
    }

    /// ways, and scenes with their ways, out of the project. several at once are one step
    private void Remove(IReadOnlyList<CanvasLink> links, IReadOnlyList<ulong> nodes)
    {
      var scenes = new List<string>();
      foreach (ulong node in nodes)
      {
        if (scene_of_node.TryGetValue(node, out string? scene))
        {
          scenes.Add(scene);
        }
      }
      var edges = new List<(string From, string To)>();
      foreach (CanvasLink link in links)
      {
        /// a way of a scene that is going goes with it
        if (scene_of_pin.TryGetValue(link.From, out string? from) && scene_of_pin.TryGetValue(link.To, out string? to) && !scenes.Contains(from) && !scenes.Contains(to))
        {
          edges.Add((from, to));
        }
      }
      if (edges.Count == 0 && scenes.Count == 0)
      {
        return;
      }

      string step = scenes.Count > 1 ? "Remove Scenes" : scenes.Count == 1 ? "Remove Scene" : edges.Count == 1 ? "Remove Transition" : "Remove Transitions";
      SceneGraph.BeginStep(step);
      foreach ((string from, string to) in edges)
      {
        Say(SceneGraph.RemoveTransition(from, to));
      }
      foreach (string scene in scenes)
      {
        Say(SceneGraph.RemoveScene(scene));
      }
      Say(SceneGraph.EndStep());
      canvas.ClearSelection();
    }

    private void RemoveSelected()
    {
      Remove(canvas.SelectedLinks(), canvas.SelectedNodes());
    }

    private void DrawContextMenu()
    {
      if (!UIWidgets.BeginPopup("scene-graph-context"))
      {
        return;
      }

      GraphScene? scene = context?.Node is ulong node && scene_of_node.TryGetValue(node, out string? name) ? SceneGraph.FindScene(name) : null;
      GraphTransition? edge = context?.Link is CanvasLink link ? TransitionOf(link) : null;
      if (scene != null)
      {
        UIWidgets.TextDisabled(scene.Name);
        if (UIWidgets.MenuItem("Make Starting Scene", "", false, !scene.IsStarting))
        {
          Say(SceneGraph.SetStartingScene(scene.Name));
        }
        if (UIWidgets.MenuItem("Open in the Editor", "", false, !scene.IsActive))
        {
          Open(scene);
        }
        if (UIWidgets.MenuItem("Remove from the Project", "", false, !scene.IsActive && !scene.IsStarting))
        {
          Remove(Array.Empty<CanvasLink>(), new[] { NodeOf(scene.Name) });
        }
      }
      else if (edge != null)
      {
        UIWidgets.TextDisabled($"{edge.From.Name} to {edge.To.Name}");
        if (UIWidgets.MenuItem("Load Only When Asked", "", edge.LoadWhenAsked))
        {
          Say(SceneGraph.SetLoadWhenAsked(edge.From.Name, edge.To.Name, !edge.LoadWhenAsked));
        }
        if (UIWidgets.MenuItem("Remove"))
        {
          Remove(new[] { context!.Value.Link!.Value }, Array.Empty<ulong>());
        }
      }
      else
      {
        if (UIWidgets.MenuItem("Add a Scene Here"))
        {
          adding = true;
          add_at = context?.Position;
        }
        if (UIWidgets.MenuItem("Arrange"))
        {
          Arrange();
        }
        if (UIWidgets.MenuItem("Show All"))
        {
          canvas.ShowEverything();
        }
      }
      UIWidgets.EndPopup();
    }

    private GraphTransition? TransitionOf(CanvasLink link)
    {
      return scene_of_pin.TryGetValue(link.From, out string? from) && scene_of_pin.TryGetValue(link.To, out string? to) ? SceneGraph.FindTransition(from, to) : null;
    }

    /// the one scene that is selected, when it is the only thing that is
    private GraphScene? SelectedScene()
    {
      List<ulong> nodes = canvas.SelectedNodes();
      if (nodes.Count != 1 || canvas.SelectedLinks().Count != 0)
      {
        return null;
      }
      foreach (GraphScene scene in SceneGraph.Scenes)
      {
        if (NodeOf(scene.Name) == nodes[0])
        {
          return scene;
        }
      }
      return null;
    }

    private GraphTransition? SelectedTransition()
    {
      List<CanvasLink> links = canvas.SelectedLinks();
      if (links.Count != 1 || canvas.SelectedNodes().Count != 0)
      {
        return null;
      }
      foreach (GraphTransition edge in SceneGraph.Transitions)
      {
        if (LinkOf(edge).Equals(links[0]))
        {
          return edge;
        }
      }
      return null;
    }

    private static void Open(GraphScene scene)
    {
      foreach (ProjectScene listed in ProjectScenes.All)
      {
        if (listed.Name == scene.Name)
        {
          ProjectScenes.Activate(listed);
          return;
        }
      }
    }

    /// shows why a change was not made. true when it was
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

    private void DrawPanel()
    {
      if (SceneGraph.Problems.Count > 0 && UIWidgets.CollapsingHeader($"Wrong in the project file ({SceneGraph.Problems.Count})###problems"))
      {
        foreach (string problem in SceneGraph.Problems)
        {
          UIWidgets.TextWrapped(problem);
        }
        UIWidgets.TextDisabled("A change made here writes the graph without them.");
        UIWidgets.Separator();
      }

      if (adding)
      {
        DrawAddScene();
        UIWidgets.Spacing();
      }

      if (SelectedTransition() is GraphTransition edge)
      {
        DrawTransition(edge);
      }
      else if (SelectedScene() is GraphScene scene)
      {
        DrawScene(scene);
      }
      else
      {
        UIWidgets.TextWrapped("Select a scene or a way between two scenes to change it here.");
        UIWidgets.Spacing();
        UIWidgets.TextDisabled("Double click a scene to open it.");
        UIWidgets.TextDisabled("A green scene is where the game starts.");
        UIWidgets.TextDisabled("Delete removes what is selected.");
        UIWidgets.TextDisabled("A dashed way leads to a scene that is");
        UIWidgets.TextDisabled("loaded only when a script asks for it.");
      }
    }

    private void DrawTransition(GraphTransition edge)
    {
      UIWidgets.SeparatorText("Transition");
      UIWidgets.Text($"{edge.From.Name}  to  {edge.To.Name}");

      bool when_asked = edge.LoadWhenAsked;
      if (UIWidgets.Checkbox("Load only when asked", ref when_asked))
      {
        Say(SceneGraph.SetLoadWhenAsked(edge.From.Name, edge.To.Name, when_asked));
        return;
      }
      UIWidgets.HelpMarker($"Off, '{edge.To.Name}' is loaded while '{edge.From.Name}' is the active scene. On, it is loaded when a script asks for it, or when the change is asked for.");

      if (DrawFunctions("On the way out", new FunctionList(edge.From.Name, edge.To.Name, false), edge.OnExit) ||
          DrawFunctions("On the way in", new FunctionList(edge.From.Name, edge.To.Name, true), edge.OnEnter))
      {
        return;
      }
      DrawHandlers(edge.From.Name, edge.To.Name);

      UIWidgets.Spacing();
      if (UIWidgets.Button("Remove Transition"))
      {
        Remove(new[] { LinkOf(edge) }, Array.Empty<ulong>());
      }
    }

    /// a scene by its name, and by its file when it has one somewhere of its own. with no
    ///  file given the file is in the project's assets/scenes, named for the scene: the
    ///  one that is there, or a new one
    private void DrawAddScene()
    {
      UIWidgets.SeparatorText("Add a scene");
      UIWidgets.SetNextItemWidth(-1f);
      UIWidgets.InputTextWithHint("###add-scene-name", "its name", ref add_name, 128);
      UIWidgets.SetNextItemWidth(-70f);
      UIWidgets.InputTextWithHint("###add-scene-file", "its file, if elsewhere", ref add_file, 512);
      UIWidgets.SameLine();
      if (UIWidgets.Button("Browse"))
      {
        /// answered on a later frame, when a file was picked
        Dialogs.PickFile(picked => add_file = picked);
      }

      string name = add_name.Trim();
      string file = add_file.Trim().Trim('"');
      if (file.Length == 0 && name.Length > 0)
      {
        /// said before it is done: where the file is, and whether it is written
        string named = SceneGraph.NewSceneFile(name);
        /// a path is long: it goes over as many lines as it needs
        UIWidgets.TextWrapped(named);
        UIWidgets.TextDisabled(System.IO.File.Exists(named) ? "That file is there: it is the scene's." : "It is written new, with a camera in it.");
      }
      else if (file.Length > 0 && name.Length == 0)
      {
        UIWidgets.TextDisabled("Named for its file: " + System.IO.Path.GetFileNameWithoutExtension(file));
      }

      UIWidgets.BeginDisabled(name.Length == 0 && file.Length == 0);
      if (UIWidgets.Button("Add to the Project"))
      {
        if (name.Length == 0)
        {
          name = System.IO.Path.GetFileNameWithoutExtension(file);
        }
        Added(name, SceneGraph.AddScene(name, file));
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      if (UIWidgets.Button("Done"))
      {
        adding = false;
      }
      UIWidgets.Separator();
    }

    /// a scene that was added is put where it was asked for and is what is selected
    private void Added(string name, string refusal)
    {
      if (!Say(refusal))
      {
        return;
      }
      if (add_at is Vec2 place)
      {
        canvas.SetNodePosition(NodeOf(name), place);
      }
      canvas.SelectNode(NodeOf(name));
      adding = false;
      add_at = null;
      add_name = "";
      add_file = "";
    }

    private void DrawScene(GraphScene scene)
    {
      UIWidgets.SeparatorText("Scene");

      /// the name is the scene's until the field is left: then it is the project's
      if (name_buffer_for != scene.Name)
      {
        name_buffer_for = scene.Name;
        name_buffer = scene.Name;
      }
      UIWidgets.SetNextItemWidth(-1f);
      UIWidgets.InputText("###scene-name", ref name_buffer, 128);
      if (UIWidgets.IsItemDeactivatedAfterEdit() && name_buffer != scene.Name)
      {
        string old_name = scene.Name;
        string new_name = name_buffer;
        if (Say(SceneGraph.RenameScene(old_name, new_name)))
        {
          name_buffer_for = new_name;
          canvas.SelectNode(NodeOf(new_name));
        }
        else
        {
          name_buffer = old_name;
        }
        return;
      }

      UIWidgets.TextDisabled(scene.Path);
      UIWidgets.TextDisabled(scene.LoadState switch
      {
        SceneLoadState.Loaded => scene.IsActive ? "Loaded, and the scene in the editor." : "Loaded.",
        SceneLoadState.Loading => "Loading.",
        SceneLoadState.Failed => "It could not be loaded.",
        _ => "Not loaded.",
      });

      UIWidgets.BeginDisabled(scene.IsStarting);
      if (UIWidgets.Button(scene.IsStarting ? "The Starting Scene" : "Make Starting Scene"))
      {
        Say(SceneGraph.SetStartingScene(scene.Name));
        UIWidgets.EndDisabled();
        return;
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(scene.IsActive);
      if (UIWidgets.Button("Open in the Editor"))
      {
        Open(scene);
      }
      UIWidgets.EndDisabled();

      /// its file stays where it is: only the project lets go of it
      UIWidgets.BeginDisabled(scene.IsActive || scene.IsStarting);
      if (UIWidgets.Button("Remove from the Project"))
      {
        UIWidgets.EndDisabled();
        Remove(Array.Empty<CanvasLink>(), new[] { NodeOf(scene.Name) });
        return;
      }
      UIWidgets.EndDisabled();
      if (scene.IsActive || scene.IsStarting)
      {
        UIWidgets.SameLine();
        UIWidgets.HelpMarker(scene.IsStarting ? "The starting scene stays until another is made the starting scene." : "The scene in the editor stays until another is opened.");
      }

      if (DrawFunctions("When it is left, whichever way", new FunctionList(scene.Name, "", false), scene.OnExit) ||
          DrawFunctions("When it is entered, whichever way", new FunctionList(scene.Name, "", true), scene.OnEnter))
      {
        return;
      }
      DrawHandlers(scene.Name, "");
    }

    /// one list of functions: each with its language, whether it is there, and what moves
    ///  it, takes it out or puts another in its place. true when the list was changed,
    ///  and what was being drawn from is no longer what there is
    private bool DrawFunctions(string label, FunctionList list, List<GraphFunction> functions)
    {
      UIWidgets.SeparatorText(label);
      UIWidgets.PushID(label);
      bool changed = false;
      for (int i = 0; i < functions.Count && !changed; i++)
      {
        GraphFunction function = functions[i];
        UIWidgets.PushID(i);
        UIWidgets.BeginDisabled(i == 0);
        if (UIWidgets.SmallButton("^"))
        {
          changed = Say(SceneGraph.MoveFunction(list, i, i - 1));
        }
        UIWidgets.EndDisabled();
        UIWidgets.SameLine();
        UIWidgets.BeginDisabled(i == functions.Count - 1);
        if (!changed && UIWidgets.SmallButton("v"))
        {
          changed = Say(SceneGraph.MoveFunction(list, i, i + 1));
        }
        UIWidgets.EndDisabled();
        UIWidgets.SameLine();
        if (!changed && UIWidgets.SmallButton("x"))
        {
          changed = Say(SceneGraph.RemoveFunction(list, i));
        }
        UIWidgets.SameLine();
        UIWidgets.TextDisabled(kLanguageNames[(int)function.Language]);
        UIWidgets.SameLine();
        if (function.IsThere)
        {
          UIWidgets.Text(function.Name);
        }
        else
        {
          UIWidgets.TextColored(kMissing, function.Name + "  (not found)");
          if (UIWidgets.IsItemHovered())
          {
            UIWidgets.SetTooltip("The project's scripts have no such function now. It is not run.");
          }
        }
        UIWidgets.PopID();
      }

      if (!changed)
      {
        changed = DrawPicker(list);
      }
      UIWidgets.PopID();
      return changed;
    }

    /// "Add": the functions the project has, by language, and a name typed by hand
    private bool DrawPicker(FunctionList list)
    {
      if (UIWidgets.SmallButton("+ Add a function"))
      {
        for (int language = 0; language < known.Length; language++)
        {
          known[language].Clear();
          known[language].AddRange(SceneGraph.KnownFunctions((FunctionLanguage)language));
        }
        typed_name = "";
        UIWidgets.OpenPopup("pick-function");
      }

      if (!UIWidgets.BeginPopup("pick-function"))
      {
        return false;
      }

      bool changed = false;
      for (int language = 0; language < known.Length && !changed; language++)
      {
        UIWidgets.SeparatorText(kLanguageNames[language]);
        if (known[language].Count == 0)
        {
          UIWidgets.TextDisabled(language == (int)FunctionLanguage.CSharp ? "No method is marked with [CallbackBinding]." : "The project has none.");
        }
        foreach (string name in known[language])
        {
          if (UIWidgets.Selectable($"{name}###{language}-{name}"))
          {
            changed = Say(SceneGraph.AddFunction(list, (FunctionLanguage)language, name));
            UIWidgets.CloseCurrentPopup();
            break;
          }
        }
      }

      if (!changed)
      {
        UIWidgets.SeparatorText("By name");
        for (int language = 0; language < kLanguageNames.Length; language++)
        {
          if (UIWidgets.RadioButton(kLanguageNames[language], (int)typed_language == language))
          {
            typed_language = (FunctionLanguage)language;
          }
          UIWidgets.SameLine();
        }
        UIWidgets.NewLine();
        UIWidgets.SetNextItemWidth(220f);
        UIWidgets.InputTextWithHint("###typed-function", "a function's name", ref typed_name, 256);
        /// Enter in the field is the button
        bool entered = UIWidgets.IsItemDeactivatedAfterEdit() && UIWidgets.IsKeyPressed(Key.Enter, false);
        UIWidgets.SameLine();
        if ((UIWidgets.Button("Add") || entered) && typed_name.Trim().Length > 0)
        {
          changed = Say(SceneGraph.AddFunction(list, typed_language, typed_name.Trim()));
          UIWidgets.CloseCurrentPopup();
        }
      }
      UIWidgets.EndPopup();
      return changed;
    }

    /// what the project's command-language sources handle of the same moments. it runs
    ///  as well as what is listed above, and is changed in the script
    private static void DrawHandlers(string scene, string other)
    {
      bool any = false;
      foreach (GraphHandler handler in SceneGraph.Handlers)
      {
        /// an edge shows the handlers of that one way; a scene, those of every way
        bool of_edge = other.Length > 0 && ((!handler.OnEnter && handler.Scene == scene && handler.Other == other) || (handler.OnEnter && handler.Scene == other && handler.Other == scene));
        bool of_scene = other.Length == 0 && handler.Scene == scene && handler.Other.Length == 0;
        if (!of_edge && !of_scene)
        {
          continue;
        }
        if (!any)
        {
          any = true;
          UIWidgets.SeparatorText("In scripts");
        }
        string written = handler.Other.Length == 0 ? $"on {(handler.OnEnter ? "enter" : "exit")} \"{handler.Scene}\"" :
                         handler.OnEnter ? $"on enter \"{handler.Other}\" |> \"{handler.Scene}\"" : $"on exit \"{handler.Scene}\" |> \"{handler.Other}\"";
        UIWidgets.TextDisabled(written);
      }
      if (any)
      {
        UIWidgets.TextDisabled("Handled in the project's .ocmd files.");
      }
    }
  }
}
