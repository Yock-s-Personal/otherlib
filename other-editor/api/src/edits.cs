using System;
using OtherCsBindings;

namespace Other.Editor
{
  /// one action that is one undo step. made by Edits.Begin and ended by being disposed
  public struct EditScope : IDisposable
  {
    private bool open;

    internal EditScope(bool open)
    {
      this.open = open;
    }

    public void Dispose()
    {
      if (open)
      {
        open = false;
        Edits.End();
      }
    }

    /// ends the action with nothing recorded, for one that was put back by hand: a drag
    ///  that Escape cancelled. disposing it afterwards does nothing more
    public void Drop()
    {
      if (open)
      {
        open = false;
        Edits.Drop();
      }
    }
  }

  /// an undo of its own, which is what each asset editor has: the steps of the thing it
  ///  edits, apart from the scene's and from every other editor's
  public interface IEditHistory
  {
    bool CanUndo { get; }
    bool CanRedo { get; }
    /// what the next undo would undo. empty when there is nothing to undo
    string UndoName { get; }
    void Undo();
    void Redo();
  }

  /// whose steps Undo and Redo are, and what Save saves. they are the scene's unless an
  ///  asset editor's window is in front and says so: its window calls Claim each frame it
  ///  is the one in front, and stops when it is not
  public static class EditFocus
  {
    /// a claim holds for the frame it is made in and the one after: the window that
    ///  makes it and the keys that are checked against it are not drawn in a set order
    private const int kFramesClaimed = 2;

    private sealed class SceneHistory : IEditHistory
    {
      public bool CanUndo => Edits.CanUndo;
      public bool CanRedo => Edits.CanRedo;
      public string UndoName => Edits.UndoName;
      public void Undo() => Edits.Undo();
      public void Redo() => Edits.Redo();
    }

    private static readonly IEditHistory scene = new SceneHistory();
    private static IEditHistory? claimed;
    private static System.Action? claimed_save;
    private static int frames_left;

    /// the steps Undo and Redo are now
    public static IEditHistory Current => claimed != null && frames_left > 0 ? claimed : scene;

    /// called by an asset editor's window each frame it is the window in front. save is
    ///  what Save does while the claim holds, for an editor whose changes are held until
    ///  they are saved; with none, Save saves the scene as ever
    public static void Claim(IEditHistory history, System.Action? save = null)
    {
      claimed = history;
      claimed_save = save;
      frames_left = kFramesClaimed;
    }

    /// what the editor's Save does: the scene's, or that of the asset editor in front
    public static void Save()
    {
      if (claimed != null && frames_left > 0 && claimed_save != null)
      {
        claimed_save();
      }
      else
      {
        EditorScene.Save();
      }
    }

    public static bool CanUndo => Current.CanUndo;
    public static bool CanRedo => Current.CanRedo;
    public static string UndoName => Current.UndoName;
    public static void Undo() => Current.Undo();
    public static void Redo() => Current.Redo();

    /// once a frame, by the editor
    internal static void Frame()
    {
      if (frames_left > 0 && --frames_left == 0)
      {
        /// its window may be code of an assembly that is about to go
        claimed = null;
        claimed_save = null;
      }
    }
  }

  /// changes to the scene that can be undone. a window says what it changed and the editor
  ///  keeps the steps: nothing a window does to the scene is undoable unless it says so here.
  ///  nothing is recorded while the scene plays, since stop puts everything back
  public static unsafe class Edits
  {
    [NativeFunction("EditorEditsChanged")]
    internal static delegate* unmanaged[Cdecl]<void> NativeChanged;
    [NativeFunction("EditorEditsBegin")]
    internal static delegate* unmanaged[Cdecl]<byte*, void> NativeBegin;
    [NativeFunction("EditorEditsEnd")]
    internal static delegate* unmanaged[Cdecl]<void> NativeEnd;
    [NativeFunction("EditorEditsDrop")]
    internal static delegate* unmanaged[Cdecl]<void> NativeDrop;
    [NativeFunction("EditorEditsCanUndo")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCanUndo;
    [NativeFunction("EditorEditsCanRedo")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeCanRedo;
    [NativeFunction("EditorEditsUndo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeUndo;
    [NativeFunction("EditorEditsRedo")]
    internal static delegate* unmanaged[Cdecl]<void> NativeRedo;
    [NativeFunction("EditorEditsUndoName")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeUndoName;
    [NativeFunction("EditorEditsHasUnsaved")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeHasUnsaved;

    /// a value is being changed, perhaps over many frames (a drag, typing): called each
    ///  frame it changes. it becomes one undo step once the changes stop
    public static void Changed()
    {
      NativeChanged();
    }

    /// one action, one undo step, recorded when the scope ends:
    ///  using (Edits.Begin("Rename")) { item.Name = text; }
    ///  scopes nest, and the outermost is the step
    public static EditScope Begin(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      NativeBegin(name_utf8.Pointer);
      return new EditScope(true);
    }

    internal static void End()
    {
      NativeEnd();
    }

    internal static void Drop()
    {
      NativeDrop();
    }

    public static bool CanUndo => NativeCanUndo();
    public static bool CanRedo => NativeCanRedo();

    public static void Undo()
    {
      NativeUndo();
    }

    public static void Redo()
    {
      NativeRedo();
    }

    /// what the next undo would undo, as Begin was given it. empty for a value that was
    ///  dragged, and when there is nothing to undo
    public static string UndoName => Utf8Arg.Read(NativeUndoName());

    /// the scene holds a change that is not in its file
    public static bool HasUnsavedChanges => NativeHasUnsaved();
  }
}
