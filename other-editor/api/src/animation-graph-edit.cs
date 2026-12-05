using System;
using System.Collections.Generic;
using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  public enum AnimationParameterKind
  {
    Number = 0,
    Whole,
    Flag,
    /// a flag the transition that used it puts down again
    Trigger,
  }

  public enum AnimationCompare
  {
    Greater = 0,
    Less,
    Equal,
    NotEqual,
    /// the parameter is a trigger and is up
    Triggered,
  }

  /// a named value of the graph being edited
  public sealed class AnimationParameter
  {
    public int Index { get; internal set; }
    public string Name { get; internal set; } = "";
    public AnimationParameterKind Kind { get; internal set; }
    /// what it is when a play begins. a flag or a trigger is up when it is not 0
    public float StartsAt { get; internal set; }
  }

  /// a clip as a state names one: an .oanim by its path from where the graph's file is,
  ///  or with no path the name of a clip inside the object's own model
  public sealed class AnimationClipName
  {
    public string Name { get; internal set; } = "";
    public string Path { get; internal set; } = "";
    /// the value of the state's parameter at which the pose is this clip's alone
    public float At { get; internal set; }
    public bool IsNamed => Name.Length > 0 || Path.Length > 0;
    public override string ToString() => Path.Length > 0 ? Path : Name;
  }

  public sealed class AnimationState
  {
    public int Index { get; internal set; }
    public string Name { get; internal set; } = "";
    public float Speed { get; internal set; }
    public bool Looping { get; internal set; }
    /// where an object begins
    public bool IsEntry { get; internal set; }
    public AnimationClipName Clip { get; internal set; } = new();
    /// the number its clips are mixed along. empty: it plays its own clip
    public string BlendBy { get; internal set; } = "";
    public List<AnimationClipName> Blend { get; } = new();
  }

  /// what an object of the game that plays is doing in the graph that is open, or what
  ///  the graph played on its own in the preview is doing
  public sealed class AnimationGraphLive
  {
    /// empty for the preview's own play, which is no object's
    public string Object { get; internal set; } = "";
    public bool IsPreview => Object.Length == 0;
    public string State { get; internal set; } = "";
    /// the state a transition under way enters, or empty
    public string Entering { get; internal set; } = "";
    /// how far its state is, 0 to 1
    public float Phase { get; internal set; }
    /// how far the transition is, 0 to 1
    public float Faded { get; internal set; }
    public bool InTransition => Entering.Length > 0;
  }

  public sealed class AnimationCondition
  {
    public string Parameter { get; internal set; } = "";
    public AnimationCompare How { get; internal set; }
    public float Value { get; internal set; }
  }

  public sealed class AnimationTransition
  {
    /// its place among all of them, which is the order they are tried in
    public int Index { get; internal set; }
    /// empty: from any state
    public string From { get; internal set; } = "";
    public string To { get; internal set; } = "";
    /// the part of its length the state has to have played before this is tried
    public float ExitTime { get; internal set; }
    /// seconds the pose of the state left is faded into the pose of the state entered
    public float Length { get; internal set; }
    public List<AnimationCondition> Conditions { get; } = new();
  }

  /// the animation graph the editor is changing: a copy of what its file holds, which is
  ///  the editor's own until it is saved, with an undo of its own. a change answers with
  ///  nothing when it was made, and otherwise with why it was not
  public static unsafe class AnimationGraphEdit
  {
    [NativeFunction("EditorAnimationGraphOpen")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeOpen;
    [NativeFunction("EditorAnimationGraphClose")]
    internal static delegate* unmanaged[Cdecl]<void> NativeClose;
    [NativeFunction("EditorAnimationGraphState")]
    internal static delegate* unmanaged[Cdecl]<ulong*, uint> NativeState;
    [NativeFunction("EditorAnimationGraphFile")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeFile;
    [NativeFunction("EditorAnimationGraphName")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeName;
    [NativeFunction("EditorAnimationGraphProblems")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeProblems;
    [NativeFunction("EditorAnimationGraphSave")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeSave;
    [NativeFunction("EditorAnimationGraphCheckDisk")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCheckDisk;
    [NativeFunction("EditorAnimationGraphReload")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeReload;
    [NativeFunction("EditorAnimationGraphKeepCopy")]
    internal static delegate* unmanaged[Cdecl]<void> NativeKeepCopy;
    [NativeFunction("EditorAnimationGraphCreate")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeCreate;
    [NativeFunction("EditorAnimationGraphUndo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeUndo;
    [NativeFunction("EditorAnimationGraphRedo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeRedo;
    [NativeFunction("EditorAnimationGraphUndoName")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeUndoName;
    [NativeFunction("EditorAnimationGraphStepBegin")]
    internal static delegate* unmanaged[Cdecl]<byte*, void> NativeStepBegin;
    [NativeFunction("EditorAnimationGraphStepEnd")]
    internal static delegate* unmanaged[Cdecl]<void> NativeStepEnd;
    [NativeFunction("EditorAnimationGraphParameterCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeParameterCount;
    [NativeFunction("EditorAnimationGraphParameterAt")]
    internal static delegate* unmanaged[Cdecl]<int, int*, float*, byte*> NativeParameterAt;
    [NativeFunction("EditorAnimationGraphStateCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeStateCount;
    [NativeFunction("EditorAnimationGraphStateAt")]
    internal static delegate* unmanaged[Cdecl]<int, float*, uint*, int*, byte*> NativeStateAt;
    [NativeFunction("EditorAnimationGraphStateText")]
    internal static delegate* unmanaged[Cdecl]<int, int, byte*> NativeStateText;
    [NativeFunction("EditorAnimationGraphBlendClipAt")]
    internal static delegate* unmanaged[Cdecl]<int, int, float*, NativeBool32, byte*> NativeBlendClipAt;
    [NativeFunction("EditorAnimationGraphTransitionCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeTransitionCount;
    [NativeFunction("EditorAnimationGraphTransitionAt")]
    internal static delegate* unmanaged[Cdecl]<int, float*, float*, int*, NativeBool32, byte*> NativeTransitionAt;
    [NativeFunction("EditorAnimationGraphConditionAt")]
    internal static delegate* unmanaged[Cdecl]<int, int, int*, float*, byte*> NativeConditionAt;
    [NativeFunction("EditorAnimationGraphAddParameter")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, byte*> NativeAddParameter;
    [NativeFunction("EditorAnimationGraphRemoveParameter")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeRemoveParameter;
    [NativeFunction("EditorAnimationGraphRenameParameter")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, byte*> NativeRenameParameter;
    [NativeFunction("EditorAnimationGraphSetParameter")]
    internal static delegate* unmanaged[Cdecl]<int, int, float, byte*> NativeSetParameter;
    [NativeFunction("EditorAnimationGraphAddState")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, float, NativeBool32, byte*> NativeAddState;
    [NativeFunction("EditorAnimationGraphRemoveState")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeRemoveState;
    [NativeFunction("EditorAnimationGraphRenameState")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, byte*> NativeRenameState;
    [NativeFunction("EditorAnimationGraphSetState")]
    internal static delegate* unmanaged[Cdecl]<int, float, NativeBool32, byte*> NativeSetState;
    [NativeFunction("EditorAnimationGraphSetClip")]
    internal static delegate* unmanaged[Cdecl]<int, int, byte*, byte*, byte*> NativeSetClip;
    [NativeFunction("EditorAnimationGraphSetBlendBy")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, byte*> NativeSetBlendBy;
    [NativeFunction("EditorAnimationGraphAddBlendClip")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeAddBlendClip;
    [NativeFunction("EditorAnimationGraphRemoveBlendClip")]
    internal static delegate* unmanaged[Cdecl]<int, int, byte*> NativeRemoveBlendClip;
    [NativeFunction("EditorAnimationGraphSetBlendAt")]
    internal static delegate* unmanaged[Cdecl]<int, int, float, byte*> NativeSetBlendAt;
    [NativeFunction("EditorAnimationGraphSetEntry")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeSetEntry;
    [NativeFunction("EditorAnimationGraphAddTransition")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeAddTransition;
    [NativeFunction("EditorAnimationGraphRemoveTransition")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeRemoveTransition;
    [NativeFunction("EditorAnimationGraphRemoveLink")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeRemoveLink;
    [NativeFunction("EditorAnimationGraphMoveTransition")]
    internal static delegate* unmanaged[Cdecl]<int, int, byte*> NativeMoveTransition;
    [NativeFunction("EditorAnimationGraphSetTransition")]
    internal static delegate* unmanaged[Cdecl]<int, float, float, byte*> NativeSetTransition;
    [NativeFunction("EditorAnimationGraphAddCondition")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeAddCondition;
    [NativeFunction("EditorAnimationGraphRemoveCondition")]
    internal static delegate* unmanaged[Cdecl]<int, int, byte*> NativeRemoveCondition;
    [NativeFunction("EditorAnimationGraphSetCondition")]
    internal static delegate* unmanaged[Cdecl]<int, int, byte*, int, float, byte*> NativeSetCondition;
    [NativeFunction("EditorAnimationGraphPlace")]
    internal static delegate* unmanaged[Cdecl]<byte*, float*, NativeBool32> NativePlace;
    [NativeFunction("EditorAnimationGraphPlacesBegin")]
    internal static delegate* unmanaged[Cdecl]<void> NativePlacesBegin;
    [NativeFunction("EditorAnimationGraphPlaceSet")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, float, void> NativePlaceSet;
    [NativeFunction("EditorAnimationGraphPlacesEnd")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32, void> NativePlacesEnd;
    [NativeFunction("EditorAnimationGraphLive")]
    internal static delegate* unmanaged[Cdecl]<float*, float*, NativeBool32> NativeLive;
    [NativeFunction("EditorAnimationGraphLiveText")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeLiveText;
    [NativeFunction("EditorAnimationGraphLiveValue")]
    internal static delegate* unmanaged[Cdecl]<byte*, float*, NativeBool32> NativeLiveValue;
    [NativeFunction("EditorAnimationGraphLiveSet")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, NativeBool32> NativeLiveSet;
    [NativeFunction("EditorAnimationGraphPreview")]
    internal static delegate* unmanaged[Cdecl]<int*, int*, uint*, ulong> NativePreview;
    [NativeFunction("EditorAnimationGraphPreviewTurn")]
    internal static delegate* unmanaged[Cdecl]<float, float, void> NativePreviewTurn;
    [NativeFunction("EditorAnimationGraphPreviewDraws")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativePreviewDraws;
    [NativeFunction("EditorAnimationGraphPreviewCommand")]
    internal static delegate* unmanaged[Cdecl]<int, void> NativePreviewCommand;
    [NativeFunction("EditorAnimationGraphPreviewText")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativePreviewText;
    [NativeFunction("EditorAnimationGraphPreviewSetModel")]
    internal static delegate* unmanaged[Cdecl]<byte*, void> NativePreviewSetModel;

    /// what the node every state can be left from is called where places are kept and a
    ///  transition is asked for. no state can be called it
    public const string AnyState = "<any>";

    private const uint kOpen = 1u << 0;
    private const uint kDirty = 1u << 1;
    private const uint kChangedOnDisk = 1u << 2;
    private const uint kCanUndo = 1u << 3;
    private const uint kCanRedo = 1u << 4;

    private static readonly List<AnimationParameter> parameters = new();
    private static readonly List<AnimationState> states = new();
    private static readonly List<AnimationTransition> transitions = new();
    private static readonly List<string> problems = new();
    private static bool read;
    private static ulong read_revision;

    private sealed class CopyHistory : IEditHistory
    {
      public bool CanUndo => (State(out _) & kCanUndo) != 0;
      public bool CanRedo => (State(out _) & kCanRedo) != 0;
      public string UndoName => Utf8Arg.Read(NativeUndoName());
      public void Undo() => NativeUndo();
      public void Redo() => NativeRedo();
    }

    /// the copy's own undo: the graph's window claims it while it is in front
    public static IEditHistory History { get; } = new CopyHistory();

    private static uint State(out ulong revision)
    {
      ulong now = 0;
      uint flags = NativeState(&now);
      revision = now;
      return flags;
    }

    public static bool IsOpen => (State(out _) & kOpen) != 0;
    /// the copy is not what the file holds
    public static bool IsDirty => (State(out _) & kDirty) != 0;
    /// the file was written by something else while the copy has changes of its own
    public static bool ChangedOnDisk => (State(out _) & kChangedOnDisk) != 0;
    /// goes up whenever the copy, where its nodes are, or what is known of its file is
    ///  not what it was
    public static ulong Revision
    {
      get
      {
        State(out ulong revision);
        return revision;
      }
    }

    public static string File => Utf8Arg.Read(NativeFile());
    public static string Name => Utf8Arg.Read(NativeName());

    /// the copy's parts, read again only when it changed
    public static IReadOnlyList<AnimationParameter> Parameters
    {
      get
      {
        Follow();
        return parameters;
      }
    }

    public static IReadOnlyList<AnimationState> States
    {
      get
      {
        Follow();
        return states;
      }
    }

    /// in the order they are tried in
    public static IReadOnlyList<AnimationTransition> Transitions
    {
      get
      {
        Follow();
        return transitions;
      }
    }

    /// what is wrong with the copy as it stands. one with any is not saved
    public static IReadOnlyList<string> Problems
    {
      get
      {
        Follow();
        return problems;
      }
    }

    public static AnimationState? FindState(string name)
    {
      foreach (AnimationState state in States)
      {
        if (state.Name == name)
        {
          return state;
        }
      }
      return null;
    }

    public static AnimationParameter? FindParameter(string name)
    {
      foreach (AnimationParameter parameter in Parameters)
      {
        if (parameter.Name == name)
        {
          return parameter;
        }
      }
      return null;
    }

    private static void Follow()
    {
      State(out ulong revision);
      if (read && revision == read_revision)
      {
        return;
      }
      read = true;
      read_revision = revision;

      parameters.Clear();
      int parameter_count = NativeParameterCount();
      for (int i = 0; i < parameter_count; i++)
      {
        int kind = 0;
        float starts_at = 0f;
        string name = Utf8Arg.Read(NativeParameterAt(i, &kind, &starts_at));
        parameters.Add(new AnimationParameter { Index = i, Name = name, Kind = kind >= 0 && kind <= (int)AnimationParameterKind.Trigger ? (AnimationParameterKind)kind : AnimationParameterKind.Number, StartsAt = starts_at });
      }

      states.Clear();
      int state_count = NativeStateCount();
      for (int i = 0; i < state_count; i++)
      {
        float speed = 1f;
        uint flags = 0;
        int blend_clips = 0;
        string name = Utf8Arg.Read(NativeStateAt(i, &speed, &flags, &blend_clips));
        var state = new AnimationState
        {
          Index = i,
          Name = name,
          Speed = speed,
          Looping = (flags & 1u) != 0,
          IsEntry = (flags & 2u) != 0,
          Clip = new AnimationClipName { Name = Utf8Arg.Read(NativeStateText(i, 0)), Path = Utf8Arg.Read(NativeStateText(i, 1)) },
          BlendBy = Utf8Arg.Read(NativeStateText(i, 2)),
        };
        for (int k = 0; k < blend_clips; k++)
        {
          float at = 0f;
          string clip_name = Utf8Arg.Read(NativeBlendClipAt(i, k, &at, false));
          state.Blend.Add(new AnimationClipName { Name = clip_name, Path = Utf8Arg.Read(NativeBlendClipAt(i, k, &at, true)), At = at });
        }
        states.Add(state);
      }

      transitions.Clear();
      int transition_count = NativeTransitionCount();
      for (int i = 0; i < transition_count; i++)
      {
        float exit_time = 0f;
        float length = 0f;
        int conditions = 0;
        string from = Utf8Arg.Read(NativeTransitionAt(i, &exit_time, &length, &conditions, false));
        var transition = new AnimationTransition { Index = i, From = from, To = Utf8Arg.Read(NativeTransitionAt(i, &exit_time, &length, &conditions, true)), ExitTime = exit_time, Length = length };
        for (int k = 0; k < conditions; k++)
        {
          int how = 0;
          float value = 0f;
          string parameter = Utf8Arg.Read(NativeConditionAt(i, k, &how, &value));
          transition.Conditions.Add(new AnimationCondition { Parameter = parameter, How = how >= 0 && how <= (int)AnimationCompare.Triggered ? (AnimationCompare)how : AnimationCompare.Greater, Value = value });
        }
        transitions.Add(transition);
      }

      problems.Clear();
      string wrong = Utf8Arg.Read(NativeProblems());
      if (wrong.Length > 0)
      {
        problems.AddRange(wrong.Split('\n'));
      }
    }

    /// takes a copy of a graph's file to change. the copy of another that was open is
    ///  let go, with whatever of it was not saved
    public static string Open(string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeOpen(file_utf8.Pointer));
    }

    public static void Close() => NativeClose();

    /// writes the file. refused while anything is wrong with the copy
    public static string Save() => Utf8Arg.Read(NativeSave());

    /// looks at whether the file was written by something else. with no changes of the
    ///  editor's own the copy follows the file at once; with some, ChangedOnDisk says so
    ///  until Reload or KeepCopy
    public static bool CheckDisk() => NativeCheckDisk();

    /// reads the file again and lets the copy's changes go
    public static string Reload() => Utf8Arg.Read(NativeReload());

    /// keeps the copy: the next Save writes it over what the file has
    public static void KeepCopy() => NativeKeepCopy();

    /// a new graph's file, named for the graph, with one state. refused when a file is
    ///  there, and for a name that is not one word
    public static string Create(string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeCreate(file_utf8.Pointer));
    }

    /// what is changed between the two is one step of the undo
    public static void BeginStep(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      NativeStepBegin(name_utf8.Pointer);
    }

    public static void EndStep() => NativeStepEnd();

    public static string AddParameter(string name, AnimationParameterKind kind)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeAddParameter(name_utf8.Pointer, (int)kind));
    }

    /// refused while a condition or a blend reads it
    public static string RemoveParameter(AnimationParameter parameter) => Utf8Arg.Read(NativeRemoveParameter(parameter.Index));

    /// it has its new name in every condition and blend that reads it
    public static string RenameParameter(AnimationParameter parameter, string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeRenameParameter(parameter.Index, name_utf8.Pointer));
    }

    public static string SetParameter(AnimationParameter parameter, AnimationParameterKind kind, float starts_at)
    {
      return Utf8Arg.Read(NativeSetParameter(parameter.Index, (int)kind, starts_at));
    }

    /// at is where its node goes on the canvas, when that was asked for
    public static string AddState(string name, Vec2? at = null)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeAddState(name_utf8.Pointer, at?.X ?? 0f, at?.Y ?? 0f, at.HasValue));
    }

    /// its transitions go with it. the last state is kept
    public static string RemoveState(AnimationState state) => Utf8Arg.Read(NativeRemoveState(state.Index));

    public static string RenameState(AnimationState state, string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeRenameState(state.Index, name_utf8.Pointer));
    }

    public static string SetState(AnimationState state, float speed, bool looping) => Utf8Arg.Read(NativeSetState(state.Index, speed, looping));

    /// a clip inside the object's own model by its name, or an .oanim by its path from
    ///  where the graph's file is. blend_clip -1 is the state's own clip
    public static string SetClip(AnimationState state, int blend_clip, string name, string path)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetClip(state.Index, blend_clip, name_utf8.Pointer, path_utf8.Pointer));
    }

    /// the number its clips are mixed along. empty: it plays its own clip
    public static string SetBlendBy(AnimationState state, string parameter)
    {
      using var parameter_utf8 = new Utf8Arg(parameter, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetBlendBy(state.Index, parameter_utf8.Pointer));
    }

    public static string AddBlendClip(AnimationState state) => Utf8Arg.Read(NativeAddBlendClip(state.Index));
    public static string RemoveBlendClip(AnimationState state, int index) => Utf8Arg.Read(NativeRemoveBlendClip(state.Index, index));
    public static string SetBlendAt(AnimationState state, int index, float at) => Utf8Arg.Read(NativeSetBlendAt(state.Index, index, at));
    public static string SetEntry(AnimationState state) => Utf8Arg.Read(NativeSetEntry(state.Index));

    /// from empty or AnyState: from any state. it is tried after the others
    public static string AddTransition(string from, string to)
    {
      using var from_utf8 = new Utf8Arg(from, stackalloc byte[Utf8Arg.StackSize]);
      using var to_utf8 = new Utf8Arg(to, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeAddTransition(from_utf8.Pointer, to_utf8.Pointer));
    }

    public static string RemoveTransition(AnimationTransition transition) => Utf8Arg.Read(NativeRemoveTransition(transition.Index));

    /// every transition from one state to another: what a link of the canvas is
    public static string RemoveLink(string from, string to)
    {
      using var from_utf8 = new Utf8Arg(from, stackalloc byte[Utf8Arg.StackSize]);
      using var to_utf8 = new Utf8Arg(to, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeRemoveLink(from_utf8.Pointer, to_utf8.Pointer));
    }

    /// earlier or later among all of them
    public static string MoveTransition(AnimationTransition transition, int by) => Utf8Arg.Read(NativeMoveTransition(transition.Index, by));

    public static string SetTransition(AnimationTransition transition, float exit_time, float length)
    {
      return Utf8Arg.Read(NativeSetTransition(transition.Index, exit_time, length));
    }

    /// on the graph's first parameter. refused in a graph with none
    public static string AddCondition(AnimationTransition transition) => Utf8Arg.Read(NativeAddCondition(transition.Index));
    public static string RemoveCondition(AnimationTransition transition, int index) => Utf8Arg.Read(NativeRemoveCondition(transition.Index, index));

    /// a trigger is only asked for, and nothing else is: how is made to suit the parameter
    public static string SetCondition(AnimationTransition transition, int index, string parameter, AnimationCompare how, float value)
    {
      using var parameter_utf8 = new Utf8Arg(parameter, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetCondition(transition.Index, index, parameter_utf8.Pointer, (int)how, value));
    }

    /// where a node is drawn, by its state's name or AnyState. false when it has no place
    public static bool TryGetPlace(string node, out Vec2 place)
    {
      using var node_utf8 = new Utf8Arg(node, stackalloc byte[Utf8Arg.StackSize]);
      float* position = stackalloc float[2];
      bool placed = NativePlace(node_utf8.Pointer, position);
      place = placed ? new Vec2(position[0], position[1]) : default;
      return placed;
    }

    /// places are said between the two. recorded, they are a person's and one undo step
    public static void BeginPlaces() => NativePlacesBegin();

    public static void SetPlace(string node, Vec2 place)
    {
      using var node_utf8 = new Utf8Arg(node, stackalloc byte[Utf8Arg.StackSize]);
      NativePlaceSet(node_utf8.Pointer, place.X, place.Y);
    }

    public static void EndPlaces(string step, bool recorded)
    {
      using var step_utf8 = new Utf8Arg(step, stackalloc byte[Utf8Arg.StackSize]);
      NativePlacesEnd(step_utf8.Pointer, recorded);
    }

    /// while a game plays, or is held, and a selected object runs the graph that is open:
    ///  where that object is in it. otherwise where the preview's own play is, once it has
    ///  begun. null when there is neither
    public static AnimationGraphLive? Live
    {
      get
      {
        float phase = 0f;
        float faded = 0f;
        if (!NativeLive(&phase, &faded))
        {
          return null;
        }
        return new AnimationGraphLive
        {
          Object = Utf8Arg.Read(NativeLiveText(2)),
          State = Utf8Arg.Read(NativeLiveText(0)),
          Entering = Utf8Arg.Read(NativeLiveText(1)),
          Phase = phase,
          Faded = faded,
        };
      }
    }

    /// a parameter as that object has it now. false for one the running graph has not
    public static bool TryGetLiveValue(string parameter, out float value)
    {
      using var parameter_utf8 = new Utf8Arg(parameter, stackalloc byte[Utf8Arg.StackSize]);
      float now = 0f;
      bool known = NativeLiveValue(parameter_utf8.Pointer, &now);
      value = now;
      return known;
    }

    /// sets it on the object, as a script would: the graph and its file are not changed
    public static bool SetLiveValue(string parameter, float value)
    {
      using var parameter_utf8 = new Utf8Arg(parameter, stackalloc byte[Utf8Arg.StackSize]);
      return NativeLiveSet(parameter_utf8.Pointer, value);
    }
  }

  /// the picture of the copy on a model. while a game plays and a selected object runs the
  ///  graph it is that object as the game has it; otherwise it is the copy played on its
  ///  own, on the model that was picked. it is drawn only while a window asks for it
  public static unsafe class AnimationGraphPreview
  {
    private const uint kEnabled = 1u << 0;
    private const uint kPlaying = 1u << 1;
    private const uint kFollowed = 1u << 2;

    private static uint flags;

    /// asked for in every frame the picture is shown in. the picture is as wide as the
    ///  editor's window is: the model is in the middle of it, and the square about the
    ///  middle is what is shown
    public static UITexture Picture(out Vec2 uv_min, out Vec2 uv_max)
    {
      int width = 0;
      int height = 0;
      uint now = 0;
      ulong texture = AnimationGraphEdit.NativePreview(&width, &height, &now);
      flags = now;
      float half = width > 0 && height > 0 && width > height ? 0.5f * height / width : 0.5f;
      /// the engine's own textures have their first row at the bottom
      uv_min = new Vec2(0.5f - half, 1f);
      uv_max = new Vec2(0.5f + half, 0f);
      return UITexture.FromId(texture, width, height);
    }

    /// as the last Picture said
    public static bool Enabled => (flags & kEnabled) != 0;
    /// the copy plays on its own, and is not held
    public static bool Playing => (flags & kPlaying) != 0;
    /// the picture is of an object of the game that plays
    public static bool Followed => (flags & kFollowed) != 0;

    /// turns the camera round the model, in degrees
    public static void Turn(float right, float up) => AnimationGraphEdit.NativePreviewTurn(right, up);

    /// how many times the picture was drawn since the editor started
    public static ulong Draws => AnimationGraphEdit.NativePreviewDraws();

    public static void Play() => AnimationGraphEdit.NativePreviewCommand(0);
    public static void Pause() => AnimationGraphEdit.NativePreviewCommand(1);
    /// at the entry state again, with the parameters at what the graph says
    public static void Restart() => AnimationGraphEdit.NativePreviewCommand(2);

    /// what is shown, or why nothing is. empty when there is nothing to say
    public static string Says => Utf8Arg.Read(AnimationGraphEdit.NativePreviewText(0));

    /// the model the copy is played on, as the path a scene saves an asset by. it is kept
    ///  for the graph with the editor's working data, and is no part of the graph
    public static string Model
    {
      get => Utf8Arg.Read(AnimationGraphEdit.NativePreviewText(1));
      set
      {
        using var model_utf8 = new Utf8Arg(value, stackalloc byte[Utf8Arg.StackSize]);
        AnimationGraphEdit.NativePreviewSetModel(model_utf8.Pointer);
      }
    }
  }
}
