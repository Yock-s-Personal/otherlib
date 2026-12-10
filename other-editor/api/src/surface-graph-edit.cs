using System;
using System.Collections.Generic;
using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  /// what a kind of node is, besides its inputs and outputs
  [Flags]
  public enum SurfaceNodeTraits : uint
  {
    None = 0,
    /// one of the graph's two ends: always there, once
    Fixed = 1u << 0,
    /// it may be given a name, and is then a uniform a material gives a value to
    Named = 1u << 1,
    /// it has a value of its own
    Valued = 1u << 2,
    /// how many numbers it is is chosen
    Sized = 1u << 3,
    /// its line is an expression its user wrote
    Code = 1u << 4,
    Picture = 1u << 5,
  }

  /// a kind of node a surface graph can have
  public sealed class SurfaceNodeKind
  {
    public int Index { get; internal set; }
    /// what a file calls it, and what a node of it is asked for by
    public string Word { get; internal set; } = "";
    public string Title { get; internal set; } = "";
    /// what the list of nodes has it under. an end has none
    public string Group { get; internal set; } = "";
    public SurfaceNodeTraits Traits { get; internal set; }
    /// for one of a chosen size: the fewest and the most numbers it is
    public int LeastSize { get; internal set; }
    public int MostSize { get; internal set; }
    /// how many numbers its value is, where that is not chosen
    public int Width { get; internal set; }
    public bool Is(SurfaceNodeTraits trait) => (Traits & trait) != 0;
  }

  public sealed class SurfaceNodeInput
  {
    public int Index { get; internal set; }
    public string Name { get; internal set; } = "";
    /// the node joined to it and which of that node's outputs. 0: nothing is
    public ulong From { get; internal set; }
    public int Output { get; internal set; }
    public bool IsJoined => From != 0;
    /// what it is while nothing is joined, where it is a value to type
    public Vec4 Value { get; internal set; }
    /// how many numbers are typed for it
    public int Width { get; internal set; }
    /// it has a value to type while nothing is joined. an end's has not: it is left as
    ///  the material makes it. nor has one that is then the point's own (its uv, its normal)
    public bool IsTyped { get; internal set; }
  }

  public sealed class SurfaceNodeOutput
  {
    public int Index { get; internal set; }
    public string Name { get; internal set; } = "";
    /// how many numbers it is, as the graph stands
    public int Width { get; internal set; }
  }

  public sealed class SurfaceNode
  {
    /// its own in the graph, which it keeps
    public ulong Id { get; internal set; }
    public SurfaceNodeKind Kind { get; internal set; } = new();
    public Vec2 At { get; internal set; }
    /// its uniform's name, or empty: it is then written into the text
    public string Name { get; internal set; } = "";
    public string Code { get; internal set; } = "";
    public Vec4 Value { get; internal set; }
    public int Size { get; internal set; }
    public List<SurfaceNodeInput> Inputs { get; } = new();
    public List<SurfaceNodeOutput> Outputs { get; } = new();
  }

  public sealed class SurfaceGraphProblem
  {
    /// the node it is about, or 0
    public ulong Node { get; internal set; }
    public string Text { get; internal set; } = "";
  }

  /// the surface graph the editor is changing: a copy of what its file holds, which is
  ///  the editor's own until it is saved, with an undo of its own. a save writes the graph
  ///  and the .surface file beside it, which is the file a material names. a change
  ///  answers with nothing when it was made, and otherwise with why it was not
  public static unsafe class SurfaceGraphEdit
  {
    [NativeFunction("EditorSurfaceGraphOpen")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeOpen;
    [NativeFunction("EditorSurfaceGraphClose")]
    internal static delegate* unmanaged[Cdecl]<void> NativeClose;
    [NativeFunction("EditorSurfaceGraphState")]
    internal static delegate* unmanaged[Cdecl]<ulong*, uint> NativeState;
    [NativeFunction("EditorSurfaceGraphText")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeText;
    [NativeFunction("EditorSurfaceGraphSave")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeSave;
    [NativeFunction("EditorSurfaceGraphCheckDisk")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCheckDisk;
    [NativeFunction("EditorSurfaceGraphReload")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeReload;
    [NativeFunction("EditorSurfaceGraphKeepCopy")]
    internal static delegate* unmanaged[Cdecl]<void> NativeKeepCopy;
    [NativeFunction("EditorSurfaceGraphCreate")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeCreate;
    [NativeFunction("EditorSurfaceGraphUndo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeUndo;
    [NativeFunction("EditorSurfaceGraphRedo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeRedo;
    [NativeFunction("EditorSurfaceGraphStepBegin")]
    internal static delegate* unmanaged[Cdecl]<byte*, void> NativeStepBegin;
    [NativeFunction("EditorSurfaceGraphStepEnd")]
    internal static delegate* unmanaged[Cdecl]<void> NativeStepEnd;
    [NativeFunction("EditorSurfaceGraphKindCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeKindCount;
    [NativeFunction("EditorSurfaceGraphKindAt")]
    internal static delegate* unmanaged[Cdecl]<int, int, uint*, byte*> NativeKindAt;
    [NativeFunction("EditorSurfaceGraphNodeCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeNodeCount;
    [NativeFunction("EditorSurfaceGraphNodeAt")]
    internal static delegate* unmanaged[Cdecl]<int, int*, float*, float*, int*, int*, int*, ulong> NativeNodeAt;
    [NativeFunction("EditorSurfaceGraphNodeText")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, byte*> NativeNodeText;
    [NativeFunction("EditorSurfaceGraphInputAt")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, ulong*, int*, float*, int*, uint*, byte*> NativeInputAt;
    [NativeFunction("EditorSurfaceGraphOutputAt")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, int*, byte*> NativeOutputAt;
    [NativeFunction("EditorSurfaceGraphAddNode")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, float, ulong*, byte*> NativeAddNode;
    [NativeFunction("EditorSurfaceGraphRemoveNode")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativeRemoveNode;
    [NativeFunction("EditorSurfaceGraphLink")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, ulong, int, byte*> NativeLink;
    [NativeFunction("EditorSurfaceGraphUnlink")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, byte*> NativeUnlink;
    [NativeFunction("EditorSurfaceGraphSetText")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, byte*, byte*> NativeSetText;
    [NativeFunction("EditorSurfaceGraphSetValue")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, float, float, float, float, byte*> NativeSetValue;
    [NativeFunction("EditorSurfaceGraphSetSize")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, byte*> NativeSetSize;
    [NativeFunction("EditorSurfaceGraphMove")]
    internal static delegate* unmanaged[Cdecl]<ulong, float, float, byte*> NativeMove;

    private const uint kOpen = 1u << 0;
    private const uint kDirty = 1u << 1;
    private const uint kChangedOnDisk = 1u << 2;
    private const uint kCanUndo = 1u << 3;
    private const uint kCanRedo = 1u << 4;

    private static readonly List<SurfaceNodeKind> kinds = new();
    private static readonly List<SurfaceNode> nodes = new();
    private static readonly List<SurfaceGraphProblem> problems = new();
    private static string text = "";
    private static bool read;
    private static ulong read_revision;

    private sealed class CopyHistory : IEditHistory
    {
      public bool CanUndo => (State(out _) & kCanUndo) != 0;
      public bool CanRedo => (State(out _) & kCanRedo) != 0;
      public string UndoName => Utf8Arg.Read(NativeText(4));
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
    /// goes up whenever the copy or what is known of its file is not what it was
    public static ulong Revision
    {
      get
      {
        State(out ulong revision);
        return revision;
      }
    }

    public static string File => Utf8Arg.Read(NativeText(0));
    public static string Name => Utf8Arg.Read(NativeText(1));
    /// the .surface file a save writes: the graph's own with that ending
    public static string SurfaceFile => Utf8Arg.Read(NativeText(5));

    /// every kind of node there is, in the order a list shows them
    public static IReadOnlyList<SurfaceNodeKind> Kinds
    {
      get
      {
        if (kinds.Count == 0)
        {
          int count = NativeKindCount();
          for (int i = 0; i < count; i++)
          {
            uint flags = 0;
            string word = Utf8Arg.Read(NativeKindAt(i, 0, &flags));
            kinds.Add(new SurfaceNodeKind
            {
              Index = i,
              Word = word,
              Title = Utf8Arg.Read(NativeKindAt(i, 1, &flags)),
              Group = Utf8Arg.Read(NativeKindAt(i, 2, &flags)),
              Traits = (SurfaceNodeTraits)(flags & 0xffu),
              LeastSize = (int)((flags >> 8) & 0xffu),
              MostSize = (int)((flags >> 16) & 0xffu),
              Width = (int)((flags >> 24) & 0xffu),
            });
          }
        }
        return kinds;
      }
    }

    /// the copy's nodes, read again only when it changed
    public static IReadOnlyList<SurfaceNode> Nodes
    {
      get
      {
        Follow();
        return nodes;
      }
    }

    /// what is wrong with what the copy would write. one with any is not saved
    public static IReadOnlyList<SurfaceGraphProblem> Problems
    {
      get
      {
        Follow();
        return problems;
      }
    }

    /// the .surface text the copy would write as it stands
    public static string Text
    {
      get
      {
        Follow();
        return text;
      }
    }

    public static SurfaceNode? Find(ulong id)
    {
      foreach (SurfaceNode node in Nodes)
      {
        if (node.Id == id)
        {
          return node;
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

      IReadOnlyList<SurfaceNodeKind> all = Kinds;
      nodes.Clear();
      int count = NativeNodeCount();
      float* place = stackalloc float[2];
      float* value = stackalloc float[4];
      float* own = stackalloc float[4];
      for (int i = 0; i < count; i++)
      {
        int kind = 0;
        int size = 0;
        int inputs = 0;
        int outputs = 0;
        ulong id = NativeNodeAt(i, &kind, place, value, &size, &inputs, &outputs);
        if (id == 0 || kind < 0 || kind >= all.Count)
        {
          continue;
        }
        var node = new SurfaceNode
        {
          Id = id,
          Kind = all[kind],
          At = new Vec2(place[0], place[1]),
          Name = Utf8Arg.Read(NativeNodeText(id, 0)),
          Code = Utf8Arg.Read(NativeNodeText(id, 1)),
          Value = new Vec4(value[0], value[1], value[2], value[3]),
          Size = size,
        };
        for (int k = 0; k < inputs; k++)
        {
          ulong from = 0;
          int output = 0;
          int width = 0;
          uint flags = 0;
          string name = Utf8Arg.Read(NativeInputAt(id, k, &from, &output, own, &width, &flags));
          node.Inputs.Add(new SurfaceNodeInput { Index = k, Name = name, From = from, Output = output, Value = new Vec4(own[0], own[1], own[2], own[3]), Width = width, IsTyped = (flags & 1u) != 0 });
        }
        for (int k = 0; k < outputs; k++)
        {
          int width = 0;
          string name = Utf8Arg.Read(NativeOutputAt(id, k, &width));
          node.Outputs.Add(new SurfaceNodeOutput { Index = k, Name = name, Width = width });
        }
        nodes.Add(node);
      }

      problems.Clear();
      string wrong = Utf8Arg.Read(NativeText(3));
      if (wrong.Length > 0)
      {
        foreach (string line in wrong.Split('\n'))
        {
          int tab = line.IndexOf('\t');
          ulong.TryParse(tab > 0 ? line.Substring(0, tab) : "0", out ulong about);
          problems.Add(new SurfaceGraphProblem { Node = about, Text = tab >= 0 ? line.Substring(tab + 1) : line });
        }
      }
      text = Utf8Arg.Read(NativeText(2));
    }

    /// takes a copy of a graph's file to change. the copy of another that was open is
    ///  let go, with whatever of it was not saved
    public static string Open(string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeOpen(file_utf8.Pointer));
    }

    public static void Close() => NativeClose();

    /// writes the graph's file and the .surface file beside it. refused while anything
    ///  is wrong with the copy, and where a .surface file no graph wrote is in the way
    public static string Save() => Utf8Arg.Read(NativeSave());

    /// looks at whether the file was written by something else. with no changes of the
    ///  editor's own the copy follows the file at once; with some, ChangedOnDisk says so
    ///  until Reload or KeepCopy
    public static bool CheckDisk() => NativeCheckDisk();

    /// reads the file again and lets the copy's changes go
    public static string Reload() => Utf8Arg.Read(NativeReload());

    /// keeps the copy: the next Save writes it over what the file has
    public static void KeepCopy() => NativeKeepCopy();

    /// a new graph's file, named for the graph, with its two ends, and the .surface file
    ///  beside it. refused when either is there, and for a name that is not one word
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

    /// a node of a kind, by the kind's word. made: the node's id, or 0
    public static string AddNode(string kind, Vec2 at, out ulong made)
    {
      using var kind_utf8 = new Utf8Arg(kind, stackalloc byte[Utf8Arg.StackSize]);
      ulong id = 0;
      string refusal = Utf8Arg.Read(NativeAddNode(kind_utf8.Pointer, at.X, at.Y, &id));
      made = id;
      return refusal;
    }

    /// what was joined to it is joined to nothing. an end is not removed
    public static string RemoveNode(ulong node) => Utf8Arg.Read(NativeRemoveNode(node));

    /// joins an output to an input: whatever was joined to the input before is not.
    ///  refused where the numbers do not fit, and where it would close a ring
    public static string Link(ulong from, int output, ulong to, int input) => Utf8Arg.Read(NativeLink(from, output, to, input));

    public static string Unlink(ulong to, int input) => Utf8Arg.Read(NativeUnlink(to, input));

    /// empty: it is written into the text and is no uniform
    public static string SetName(ulong node, string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetText(node, 0, name_utf8.Pointer));
    }

    public static string SetCode(ulong node, string code)
    {
      using var code_utf8 = new Utf8Arg(code, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetText(node, 1, code_utf8.Pointer));
    }

    public static string SetValue(ulong node, Vec4 value) => Utf8Arg.Read(NativeSetValue(node, -1, value.X, value.Y, value.Z, value.W));

    /// what an input is while nothing is joined to it
    public static string SetInputValue(ulong node, int input, Vec4 value) => Utf8Arg.Read(NativeSetValue(node, input, value.X, value.Y, value.Z, value.W));

    public static string SetSize(ulong node, int size) => Utf8Arg.Read(NativeSetSize(node, size));

    public static string Move(ulong node, Vec2 at) => Utf8Arg.Read(NativeMove(node, at.X, at.Y));
  }
}
