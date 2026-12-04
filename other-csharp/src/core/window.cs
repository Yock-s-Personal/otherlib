using System;
using OtherCsBindings;

namespace Other
{
  /// the window a game is in. in the editor the game has the Game View and not the
  ///  window: what is read is the Game View's, and what is set changes nothing and says
  ///  so once in the log. the events "window.resized" (width, height) and
  ///  "window.focus-changed" (focused) tell of a change
  public static class Window
  {
    [NativeFunction("WindowGetSize")]
    internal static unsafe delegate* unmanaged[Cdecl]<int*, void> NativeGetSize;
    [NativeFunction("WindowSetSize")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, NativeBool32> NativeSetSize;
    [NativeFunction("WindowGetFullscreen")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativeGetFullscreen;
    [NativeFunction("WindowSetFullscreen")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32, NativeBool32> NativeSetFullscreen;
    [NativeFunction("WindowGetTitle")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*> NativeGetTitle;
    [NativeFunction("WindowSetTitle")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeSetTitle;
    [NativeFunction("WindowHasKeyboard")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativeHasKeyboard;
    [NativeFunction("WindowInEditor")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativeInEditor;

    public static IntVec2 Size
    {
      get
      {
        unsafe
        {
          int* size = stackalloc int[2];
          NativeGetSize(size);
          return new IntVec2(size[0], size[1]);
        }
      }
      set { unsafe { NativeSetSize(value.X, value.Y); } }
    }

    public static bool Fullscreen
    {
      get { unsafe { return NativeGetFullscreen(); } }
      set { unsafe { NativeSetFullscreen(value); } }
    }

    /// in the editor, the project's name
    public static string Title
    {
      get { unsafe { return Utf8Arg.Read(NativeGetTitle()); } }
      set
      {
        unsafe
        {
          using var title_utf8 = new Utf8Arg(value, stackalloc byte[Utf8Arg.StackSize]);
          NativeSetTitle(title_utf8.Pointer);
        }
      }
    }

    /// whether what is typed goes to the game
    public static bool HasKeyboard
    {
      get { unsafe { return NativeHasKeyboard(); } }
    }

    /// whether the game is in the editor's Game View, where the window is not its own
    public static bool InEditor
    {
      get { unsafe { return NativeInEditor(); } }
    }
  }
}
