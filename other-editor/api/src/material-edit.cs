using System.Collections.Generic;
using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  /// one parameter of the material being edited, as its editor shows it
  public sealed class MaterialRow
  {
    public string Name { get; internal set; } = "";
    public MaterialValueKind Kind { get; internal set; }
    /// the material's own value, or the pipeline's while the material says nothing. a
    ///  number, a whole number or a truth is in X
    public Vec4 Value { get; internal set; }
    /// what the pipeline gives it when the material says nothing
    public Vec4 Default { get; internal set; }
    /// the material says it. unset, the pipeline decides
    public bool IsSet { get; internal set; }
    /// the pipeline's materials have it. one that is not is kept as it is, and is not drawn
    public bool InLayout { get; internal set; }
    /// a number of the material's own shader. unset, the shader's file decides it
    public bool InSurface { get; internal set; }
  }

  /// one texture the material being edited can carry
  public sealed class MaterialSlot
  {
    public string Name { get; internal set; } = "";
    /// as the file writes it, from where the file is. empty for none
    public string Path { get; internal set; } = "";
    public bool InLayout { get; internal set; }
    /// a picture of the material's own shader
    public bool InSurface { get; internal set; }
  }

  /// the material the editor is changing: a copy of what its file holds, which is the
  ///  editor's own until it is saved. the scene, the loaded material and the file are as
  ///  they were while values are tried; Save writes the file and gives every object with
  ///  the material the values at once. a change answers with nothing when it was made, and
  ///  otherwise with why it was not
  public static unsafe class MaterialEdit
  {
    [NativeFunction("EditorMaterialOpen")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeOpen;
    [NativeFunction("EditorMaterialClose")]
    internal static delegate* unmanaged[Cdecl]<void> NativeClose;
    [NativeFunction("EditorMaterialState")]
    internal static delegate* unmanaged[Cdecl]<ulong*, uint> NativeState;
    [NativeFunction("EditorMaterialFile")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeFile;
    [NativeFunction("EditorMaterialName")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeName;
    [NativeFunction("EditorMaterialRowCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeRowCount;
    [NativeFunction("EditorMaterialRowAt")]
    internal static delegate* unmanaged[Cdecl]<int, int*, uint*, float*, float*, byte*> NativeRowAt;
    [NativeFunction("EditorMaterialSlotCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeSlotCount;
    [NativeFunction("EditorMaterialSlotAt")]
    internal static delegate* unmanaged[Cdecl]<int, NativeBool32*, byte*> NativeSlotAt;
    [NativeFunction("EditorMaterialSlotPath")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeSlotPath;
    [NativeFunction("EditorMaterialSet")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, float*, byte*> NativeSet;
    [NativeFunction("EditorMaterialUnset")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeUnset;
    [NativeFunction("EditorMaterialSetTexture")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeSetTexture;
    [NativeFunction("EditorMaterialSlotInSurface")]
    internal static delegate* unmanaged[Cdecl]<int, NativeBool32> NativeSlotInSurface;
    [NativeFunction("EditorMaterialSurface")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeSurface;
    [NativeFunction("EditorMaterialSetSurface")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeSetSurface;
    [NativeFunction("EditorMaterialStepBegin")]
    internal static delegate* unmanaged[Cdecl]<byte*, void> NativeStepBegin;
    [NativeFunction("EditorMaterialStepEnd")]
    internal static delegate* unmanaged[Cdecl]<void> NativeStepEnd;
    [NativeFunction("EditorMaterialUndo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeUndo;
    [NativeFunction("EditorMaterialRedo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeRedo;
    [NativeFunction("EditorMaterialUndoName")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeUndoName;
    [NativeFunction("EditorMaterialSave")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeSave;
    [NativeFunction("EditorMaterialCheckDisk")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCheckDisk;
    [NativeFunction("EditorMaterialReload")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeReload;
    [NativeFunction("EditorMaterialKeepCopy")]
    internal static delegate* unmanaged[Cdecl]<void> NativeKeepCopy;
    [NativeFunction("EditorMaterialCreate")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeCreate;
    [NativeFunction("EditorMaterialAssign")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, float, byte*> NativeAssign;
    [NativeFunction("EditorMaterialPreview")]
    internal static delegate* unmanaged[Cdecl]<int*, int*, uint*, ulong> NativePreview;
    [NativeFunction("EditorMaterialPreviewTurn")]
    internal static delegate* unmanaged[Cdecl]<float, float, void> NativePreviewTurn;
    [NativeFunction("EditorMaterialPreviewDraws")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativePreviewDraws;

    private const uint kOpen = 1u << 0;
    private const uint kDirty = 1u << 1;
    private const uint kChangedOnDisk = 1u << 2;
    private const uint kCanUndo = 1u << 3;
    private const uint kCanRedo = 1u << 4;

    private static readonly List<MaterialRow> rows = new();
    private static readonly List<MaterialSlot> slots = new();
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

    /// the copy's own undo: the material editor claims it while its window is in front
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
    /// goes up whenever the copy, or what is known of its file, is not what it was
    public static ulong Revision
    {
      get
      {
        State(out ulong revision);
        return revision;
      }
    }

    /// where the file is, and what the material calls itself
    public static string File => Utf8Arg.Read(NativeFile());
    public static string Name => Utf8Arg.Read(NativeName());

    /// the parameters: the pipeline's, in its order, and then what the material has
    ///  besides. read again only when the copy changed
    public static IReadOnlyList<MaterialRow> Rows
    {
      get
      {
        Follow();
        return rows;
      }
    }

    public static IReadOnlyList<MaterialSlot> Slots
    {
      get
      {
        Follow();
        return slots;
      }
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

      rows.Clear();
      int row_count = NativeRowCount();
      float* value = stackalloc float[4];
      float* otherwise = stackalloc float[4];
      for (int i = 0; i < row_count; i++)
      {
        int kind = 0;
        uint flags = 0;
        string name = Utf8Arg.Read(NativeRowAt(i, &kind, &flags, value, otherwise));
        rows.Add(new MaterialRow
        {
          Name = name,
          Kind = kind >= 0 && kind <= (int)MaterialValueKind.Bool ? (MaterialValueKind)kind : MaterialValueKind.Float,
          Value = new Vec4(value[0], value[1], value[2], value[3]),
          Default = new Vec4(otherwise[0], otherwise[1], otherwise[2], otherwise[3]),
          IsSet = (flags & 1u) != 0,
          InLayout = (flags & 2u) != 0,
          InSurface = (flags & 4u) != 0,
        });
      }

      slots.Clear();
      int slot_count = NativeSlotCount();
      for (int i = 0; i < slot_count; i++)
      {
        NativeBool32 in_layout = false;
        string name = Utf8Arg.Read(NativeSlotAt(i, &in_layout));
        slots.Add(new MaterialSlot { Name = name, Path = Utf8Arg.Read(NativeSlotPath(i)), InLayout = in_layout, InSurface = NativeSlotInSurface(i) });
      }
    }

    /// takes a copy of a material's file to change. the copy of another that was open is
    ///  let go, with whatever of it was not saved
    public static string Open(string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeOpen(file_utf8.Pointer));
    }

    public static void Close()
    {
      NativeClose();
    }

    /// gives a parameter a value: a number, a whole number or a truth in X
    public static string Set(string name, MaterialValueKind kind, Vec4 value)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      float* four = stackalloc float[4];
      four[0] = value.X;
      four[1] = value.Y;
      four[2] = value.Z;
      four[3] = value.W;
      return Utf8Arg.Read(NativeSet(name_utf8.Pointer, (int)kind, four));
    }

    /// takes the material's own value away: the pipeline decides it again
    public static string Unset(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeUnset(name_utf8.Pointer));
    }

    /// a texture for a slot, as a path from where the material's file is. empty for none
    public static string SetTexture(string slot, string path)
    {
      using var slot_utf8 = new Utf8Arg(slot, stackalloc byte[Utf8Arg.StackSize]);
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetTexture(slot_utf8.Pointer, path_utf8.Pointer));
    }

    /// the material's own shader (a .surface file), as a path from where the material's
    ///  file is. empty for none
    public static string Surface => Utf8Arg.Read(NativeSurface());

    public static string SetSurface(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeSetSurface(path_utf8.Pointer));
    }

    /// what is changed between the two is one step of the undo: a slider while it is dragged
    public static void BeginStep(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      NativeStepBegin(name_utf8.Pointer);
    }

    public static void EndStep()
    {
      NativeStepEnd();
    }

    /// writes the file, in the form it has, and gives the loaded material the values
    public static string Save()
    {
      return Utf8Arg.Read(NativeSave());
    }

    /// looks at whether the file was written by something else. with no changes of the
    ///  editor's own the copy follows the file at once; with some, ChangedOnDisk says so
    ///  until Reload or KeepCopy. called when the asset database says the disk changed
    public static bool CheckDisk()
    {
      return NativeCheckDisk();
    }

    /// reads the file again and lets the copy's changes go
    public static string Reload()
    {
      return Utf8Arg.Read(NativeReload());
    }

    /// keeps the copy: the next Save writes it over what the file has
    public static void KeepCopy()
    {
      NativeKeepCopy();
    }

    /// a new material's file, with what the pipeline would decide said in it. refused when
    ///  a file is there, and for a name that is not letters, digits, '-' and '_'
    public static string Create(string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeCreate(file_utf8.Pointer));
    }

    /// gives the object drawn at a place of the screen the material of a file, as one
    ///  undo step of the scene
    public static string Assign(string file, Vec2 screen_place)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeAssign(file_utf8.Pointer, screen_place.X, screen_place.Y));
    }
  }

  /// the picture of the copy on a ball. it is drawn again only on a frame in which the
  ///  copy or the camera changed, and only while a window asks for it each frame
  public static unsafe class MaterialPreview
  {
    /// the picture is as wide as the editor's window is: the ball is in the middle of it,
    ///  and the square about the middle is what is shown
    public static UITexture Picture(out Vec2 uv_min, out Vec2 uv_max, out bool enabled)
    {
      int width = 0;
      int height = 0;
      uint flags = 0;
      ulong texture = MaterialEdit.NativePreview(&width, &height, &flags);
      enabled = (flags & 1u) != 0;
      float half = width > 0 && height > 0 && width > height ? 0.5f * height / width : 0.5f;
      /// the engine's own textures have their first row at the bottom
      uv_min = new Vec2(0.5f - half, 1f);
      uv_max = new Vec2(0.5f + half, 0f);
      return UITexture.FromId(texture, width, height);
    }

    /// turns the camera round the ball, in degrees
    public static void Turn(float right, float up)
    {
      MaterialEdit.NativePreviewTurn(right, up);
    }

    /// how many times the picture was drawn since the editor started
    public static ulong Draws => MaterialEdit.NativePreviewDraws();
  }
}
