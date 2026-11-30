using System.Collections.Generic;
using Other.Core;
using OtherCsBindings;

namespace Other.Editor
{
  /// the language a transition's function is written in
  /// \note the engine's transition_function::language is the same list in the same order
  public enum FunctionLanguage
  {
    CSharp = 0,
    Lua = 1,
    Ocmd = 2,
  }

  /// a function a change of scene runs, as the project file names it
  public sealed class GraphFunction
  {
    public FunctionLanguage Language { get; internal set; }
    public string Name { get; internal set; } = "";
    /// it can be run now: the project's scripts have a function of that name
    public bool IsThere { get; internal set; }
  }

  /// which list of functions: a scene's own, or an edge's, on the way out or on the way in
  public readonly struct FunctionList
  {
    /// the scene, or the scene the edge leaves
    public string Scene { get; }
    /// the scene the edge leads to. empty for the scene's own list
    public string LeadsTo { get; }
    public bool OnEnter { get; }

    public FunctionList(string scene, string leads_to, bool on_enter)
    {
      Scene = scene;
      LeadsTo = leads_to;
      OnEnter = on_enter;
    }
  }

  public sealed class GraphScene
  {
    /// what the project calls it
    public string Name { get; internal set; } = "";
    /// its file, as the project file writes it
    public string Path { get; internal set; } = "";
    public bool IsStarting { get; internal set; }
    /// it is the scene in the editor now
    public bool IsActive { get; internal set; }
    public SceneLoadState LoadState { get; internal set; } = SceneLoadState.Unknown;
    /// what runs whichever edge is taken out of it, and into it
    public List<GraphFunction> OnExit { get; } = new();
    public List<GraphFunction> OnEnter { get; } = new();
  }

  public sealed class GraphTransition
  {
    public GraphScene From { get; internal set; } = null!;
    public GraphScene To { get; internal set; } = null!;
    /// the scene it leads to is loaded only when a script asks for it
    public bool LoadWhenAsked { get; internal set; }
    public List<GraphFunction> OnExit { get; } = new();
    public List<GraphFunction> OnEnter { get; } = new();
  }

  /// a moment of a change of scene that the project's command-language sources handle
  ///  themselves: it is shown, and changed in the script
  public sealed class GraphHandler
  {
    public bool OnEnter { get; internal set; }
    public string Scene { get; internal set; } = "";
    /// the scene at the other end, for a handler of one edge. empty for every edge
    public string Other { get; internal set; } = "";
  }

  /// the open project's scenes and the ways between them, as a thing that is edited. each
  ///  change is written to the project file at once, the open project takes it, and it is
  ///  one step of an undo that is the graph's own. a change answers with nothing when it
  ///  was made, and otherwise with why it was not
  public static unsafe class SceneGraph
  {
    [NativeFunction("EditorGraphRevision")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativeRevision;
    [NativeFunction("EditorGraphHasProject")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeHasProject;
    [NativeFunction("EditorGraphSceneCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeSceneCount;
    [NativeFunction("EditorGraphSceneAt")]
    internal static delegate* unmanaged[Cdecl]<int, uint*, int*, byte*> NativeSceneAt;
    [NativeFunction("EditorGraphScenePath")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeScenePath;
    [NativeFunction("EditorGraphTransitionCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeTransitionCount;
    [NativeFunction("EditorGraphTransitionAt")]
    internal static delegate* unmanaged[Cdecl]<int, int*, int*, NativeBool32*, NativeBool32> NativeTransitionAt;
    [NativeFunction("EditorGraphFunctionCount")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, int> NativeFunctionCount;
    [NativeFunction("EditorGraphFunctionAt")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, int, int*, NativeBool32*, byte*> NativeFunctionAt;
    [NativeFunction("EditorGraphProblemCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeProblemCount;
    [NativeFunction("EditorGraphProblemAt")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeProblemAt;
    [NativeFunction("EditorGraphHandlerCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeHandlerCount;
    [NativeFunction("EditorGraphHandlerAt")]
    internal static delegate* unmanaged[Cdecl]<int, NativeBool32*, byte*> NativeHandlerAt;
    [NativeFunction("EditorGraphHandlerOther")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeHandlerOther;
    [NativeFunction("EditorGraphKnownFunctionCount")]
    internal static delegate* unmanaged[Cdecl]<int, int> NativeKnownFunctionCount;
    [NativeFunction("EditorGraphKnownFunctionAt")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeKnownFunctionAt;
    [NativeFunction("EditorGraphHasFunction")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, NativeBool32> NativeHasFunction;
    [NativeFunction("EditorGraphStepBegin")]
    internal static delegate* unmanaged[Cdecl]<byte*, void> NativeStepBegin;
    [NativeFunction("EditorGraphStepEnd")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeStepEnd;
    [NativeFunction("EditorGraphAddTransition")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeAddTransition;
    [NativeFunction("EditorGraphRemoveTransition")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeRemoveTransition;
    [NativeFunction("EditorGraphSetWhenAsked")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, byte*> NativeSetWhenAsked;
    [NativeFunction("EditorGraphSetStarting")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeSetStarting;
    [NativeFunction("EditorGraphRenameScene")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeRenameScene;
    [NativeFunction("EditorGraphAddScene")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeAddScene;
    [NativeFunction("EditorGraphAddNewScene")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeAddNewScene;
    [NativeFunction("EditorGraphRemoveScene")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeRemoveScene;
    [NativeFunction("EditorGraphNewSceneFile")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeNewSceneFile;
    [NativeFunction("EditorGraphAddFunction")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, int, byte*, byte*> NativeAddFunction;
    [NativeFunction("EditorGraphRemoveFunction")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, int, byte*> NativeRemoveFunction;
    [NativeFunction("EditorGraphMoveFunction")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, int, int, byte*> NativeMoveFunction;
    [NativeFunction("EditorGraphSetFunction")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, int, int, byte*, byte*> NativeSetFunction;
    [NativeFunction("EditorGraphCanUndo")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCanUndo;
    [NativeFunction("EditorGraphCanRedo")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCanRedo;
    [NativeFunction("EditorGraphUndo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeUndo;
    [NativeFunction("EditorGraphRedo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeRedo;
    [NativeFunction("EditorGraphUndoName")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeUndoName;
    [NativeFunction("EditorGraphPlace")]
    internal static delegate* unmanaged[Cdecl]<byte*, float*, NativeBool32> NativePlace;
    [NativeFunction("EditorGraphPlacesBegin")]
    internal static delegate* unmanaged[Cdecl]<void> NativePlacesBegin;
    [NativeFunction("EditorGraphPlaceSet")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, float, void> NativePlaceSet;
    [NativeFunction("EditorGraphPlacesEnd")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32, void> NativePlacesEnd;

    /// how many frames what is kept here is good for when nothing says it changed: whether
    ///  a function is there, and which scene is loaded, change without the graph changing
    private const int kFramesKept = 30;

    private static readonly List<GraphScene> scenes = new();
    private static readonly List<GraphTransition> transitions = new();
    private static readonly List<string> problems = new();
    private static readonly List<GraphHandler> handlers = new();
    private static bool read;
    private static ulong read_revision;
    private static int frames_kept;
    private static ulong changes;

    private sealed class GraphHistory : IEditHistory
    {
      public bool CanUndo => NativeCanUndo();
      public bool CanRedo => NativeCanRedo();
      public string UndoName => Utf8Arg.Read(NativeUndoName());
      public void Undo() => NativeUndo();
      public void Redo() => NativeRedo();
    }

    /// the graph's own undo: a window that edits the graph claims it while it is in front
    public static IEditHistory History { get; } = new GraphHistory();

    /// a project is open and loaded
    public static bool HasProject => NativeHasProject();

    /// goes up when the graph, or where its nodes are, is not what it was
    public static ulong Revision => NativeRevision();

    /// goes up each time what is kept here was read again
    public static ulong Changes => changes;

    public static IReadOnlyList<GraphScene> Scenes => scenes;
    public static IReadOnlyList<GraphTransition> Transitions => transitions;
    /// what the project file says wrong about its scenes and transitions
    public static IReadOnlyList<string> Problems => problems;
    public static IReadOnlyList<GraphHandler> Handlers => handlers;

    /// once a frame by whoever shows the graph: reads it again when it changed, and now
    ///  and then for what changes without it
    public static void Follow()
    {
      ulong revision = NativeRevision();
      if (read && revision == read_revision && ++frames_kept < kFramesKept)
      {
        return;
      }
      Read(revision);
    }

    public static GraphScene? FindScene(string name)
    {
      foreach (GraphScene scene in scenes)
      {
        if (scene.Name == name)
        {
          return scene;
        }
      }
      return null;
    }

    public static GraphTransition? FindTransition(string from, string to)
    {
      foreach (GraphTransition transition in transitions)
      {
        if (transition.From.Name == from && transition.To.Name == to)
        {
          return transition;
        }
      }
      return null;
    }

    private static void Read(ulong revision)
    {
      read = true;
      read_revision = revision;
      frames_kept = 0;
      changes++;

      scenes.Clear();
      int scene_count = NativeSceneCount();
      for (int i = 0; i < scene_count; i++)
      {
        uint flags = 0;
        int state = 0;
        var scene = new GraphScene { Name = Utf8Arg.Read(NativeSceneAt(i, &flags, &state)) };
        scene.Path = Utf8Arg.Read(NativeScenePath(i));
        scene.IsStarting = (flags & 1u) != 0;
        scene.IsActive = (flags & 2u) != 0;
        scene.LoadState = state >= 0 && state <= (int)SceneLoadState.Unknown ? (SceneLoadState)state : SceneLoadState.Unknown;
        ReadFunctions(scene.OnExit, new FunctionList(scene.Name, "", false));
        ReadFunctions(scene.OnEnter, new FunctionList(scene.Name, "", true));
        scenes.Add(scene);
      }

      transitions.Clear();
      int transition_count = NativeTransitionCount();
      for (int i = 0; i < transition_count; i++)
      {
        int from = -1;
        int to = -1;
        NativeBool32 when_asked = false;
        if (!NativeTransitionAt(i, &from, &to, &when_asked) || from < 0 || to < 0 || from >= scenes.Count || to >= scenes.Count)
        {
          continue;
        }
        var transition = new GraphTransition { From = scenes[from], To = scenes[to], LoadWhenAsked = when_asked };
        ReadFunctions(transition.OnExit, new FunctionList(transition.From.Name, transition.To.Name, false));
        ReadFunctions(transition.OnEnter, new FunctionList(transition.From.Name, transition.To.Name, true));
        transitions.Add(transition);
      }

      problems.Clear();
      int problem_count = NativeProblemCount();
      for (int i = 0; i < problem_count; i++)
      {
        problems.Add(Utf8Arg.Read(NativeProblemAt(i)));
      }

      handlers.Clear();
      int handler_count = NativeHandlerCount();
      for (int i = 0; i < handler_count; i++)
      {
        NativeBool32 on_enter = false;
        string scene = Utf8Arg.Read(NativeHandlerAt(i, &on_enter));
        handlers.Add(new GraphHandler { OnEnter = on_enter, Scene = scene, Other = Utf8Arg.Read(NativeHandlerOther(i)) });
      }
    }

    private static void ReadFunctions(List<GraphFunction> into, FunctionList list)
    {
      into.Clear();
      using var scene = new Utf8Arg(list.Scene, stackalloc byte[Utf8Arg.StackSize]);
      using var leads_to = new Utf8Arg(list.LeadsTo, stackalloc byte[Utf8Arg.StackSize]);
      int count = NativeFunctionCount(scene.Pointer, leads_to.Pointer, list.OnEnter);
      for (int i = 0; i < count; i++)
      {
        int language = 0;
        NativeBool32 there = false;
        string name = Utf8Arg.Read(NativeFunctionAt(scene.Pointer, leads_to.Pointer, list.OnEnter, i, &language, &there));
        into.Add(new GraphFunction { Language = (FunctionLanguage)language, Name = name, IsThere = there });
      }
    }

    /// what was kept is read again before the next thing is drawn from it
    private static string Changed(string refusal)
    {
      if (refusal.Length == 0)
      {
        Read(NativeRevision());
      }
      return refusal;
    }

    /// several changes as one undo step: what is changed between the two is written
    ///  once, when the step ends. EndStep answers as a change does
    public static void BeginStep(string step)
    {
      using var step_utf8 = new Utf8Arg(step, stackalloc byte[Utf8Arg.StackSize]);
      NativeStepBegin(step_utf8.Pointer);
    }

    public static string EndStep()
    {
      return Changed(Utf8Arg.Read(NativeStepEnd()));
    }

    /// a way from one scene to another. refused when the two are one, and when there is
    ///  such a way already
    public static string AddTransition(string from, string to)
    {
      using var from_utf8 = new Utf8Arg(from, stackalloc byte[Utf8Arg.StackSize]);
      using var to_utf8 = new Utf8Arg(to, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeAddTransition(from_utf8.Pointer, to_utf8.Pointer)));
    }

    public static string RemoveTransition(string from, string to)
    {
      using var from_utf8 = new Utf8Arg(from, stackalloc byte[Utf8Arg.StackSize]);
      using var to_utf8 = new Utf8Arg(to, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeRemoveTransition(from_utf8.Pointer, to_utf8.Pointer)));
    }

    public static string SetLoadWhenAsked(string from, string to, bool when_asked)
    {
      using var from_utf8 = new Utf8Arg(from, stackalloc byte[Utf8Arg.StackSize]);
      using var to_utf8 = new Utf8Arg(to, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeSetWhenAsked(from_utf8.Pointer, to_utf8.Pointer, when_asked)));
    }

    public static string SetStartingScene(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeSetStarting(name_utf8.Pointer)));
    }

    /// the scene's row, every edge that names it and the starting scene. its file keeps
    ///  its name. a script that names the scene by its old name no longer finds it
    public static string RenameScene(string name, string new_name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      using var new_utf8 = new Utf8Arg(new_name, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeRenameScene(name_utf8.Pointer, new_utf8.Pointer)));
    }

    /// a scene of a file that is there, under a name. the open project loads it. refused
    ///  for a file that is not a scene's, one that is a scene of the project already, and
    ///  one named as another scene's file is. with no file given, the file is the one
    ///  NewSceneFile says for that name, in the project's assets/scenes: added when it is
    ///  there, and written new, with a camera in it, when it is not
    public static string AddScene(string name, string file = "")
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeAddScene(name_utf8.Pointer, file_utf8.Pointer)));
    }

    /// a scene that is new: a file with a camera in it, written under the project's
    ///  assets/scenes and named for the scene. a file that is there is not written over
    public static string AddNewScene(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeAddNewScene(name_utf8.Pointer)));
    }

    /// the file AddNewScene would write for that name
    public static string NewSceneFile(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeNewSceneFile(name_utf8.Pointer));
    }

    /// the scene out of the project, with every way to and from it. the open project
    ///  unloads it; its file stays. refused for the starting scene, and for the scene in
    ///  the editor
    public static string RemoveScene(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeRemoveScene(name_utf8.Pointer)));
    }

    public static string AddFunction(FunctionList list, FunctionLanguage language, string name)
    {
      using var scene = new Utf8Arg(list.Scene, stackalloc byte[Utf8Arg.StackSize]);
      using var leads_to = new Utf8Arg(list.LeadsTo, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeAddFunction(scene.Pointer, leads_to.Pointer, list.OnEnter, (int)language, name_utf8.Pointer)));
    }

    public static string RemoveFunction(FunctionList list, int index)
    {
      using var scene = new Utf8Arg(list.Scene, stackalloc byte[Utf8Arg.StackSize]);
      using var leads_to = new Utf8Arg(list.LeadsTo, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeRemoveFunction(scene.Pointer, leads_to.Pointer, list.OnEnter, index)));
    }

    /// takes the function at one place of a list and puts it at another
    public static string MoveFunction(FunctionList list, int index, int to)
    {
      using var scene = new Utf8Arg(list.Scene, stackalloc byte[Utf8Arg.StackSize]);
      using var leads_to = new Utf8Arg(list.LeadsTo, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeMoveFunction(scene.Pointer, leads_to.Pointer, list.OnEnter, index, to)));
    }

    public static string SetFunction(FunctionList list, int index, FunctionLanguage language, string name)
    {
      using var scene = new Utf8Arg(list.Scene, stackalloc byte[Utf8Arg.StackSize]);
      using var leads_to = new Utf8Arg(list.LeadsTo, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Changed(Utf8Arg.Read(NativeSetFunction(scene.Pointer, leads_to.Pointer, list.OnEnter, index, (int)language, name_utf8.Pointer)));
    }

    /// the functions of a language that the project has for a transition to name, in the
    ///  order of the alphabet: Lua's global functions, the command language's functions,
    ///  and the C# methods marked with [CallbackBinding] that take what a transition gives
    public static List<string> KnownFunctions(FunctionLanguage language)
    {
      if (language == FunctionLanguage.CSharp)
      {
        return Other.Scenes.TransitionCallbacks();
      }

      var names = new List<string>();
      int count = NativeKnownFunctionCount((int)language);
      for (int i = 0; i < count; i++)
      {
        names.Add(Utf8Arg.Read(NativeKnownFunctionAt(i)));
      }
      return names;
    }

    public static bool HasFunction(FunctionLanguage language, string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return NativeHasFunction((int)language, name_utf8.Pointer);
    }

    /// where a scene's node is drawn. false when it has no place yet
    public static bool TryGetPlace(string name, out Vec2 place)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      float* position = stackalloc float[2];
      bool placed = NativePlace(name_utf8.Pointer, position);
      place = placed ? new Vec2(position[0], position[1]) : default;
      return placed;
    }

    /// the places of nodes are said between BeginPlaces and EndPlaces. recorded, they are
    ///  a person's: written to the editor's file for the project, and one undo step.
    ///  otherwise they are where the canvas put the nodes by itself, and are only kept
    public static void BeginPlaces()
    {
      NativePlacesBegin();
    }

    public static void SetPlace(string name, Vec2 place)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      NativePlaceSet(name_utf8.Pointer, place.X, place.Y);
    }

    public static void EndPlaces(string step, bool recorded)
    {
      using var step_utf8 = new Utf8Arg(step, stackalloc byte[Utf8Arg.StackSize]);
      NativePlacesEnd(step_utf8.Pointer, recorded);
    }
  }
}
