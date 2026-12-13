using System;
using OtherCsBindings;

namespace Other
{
  /// how a frame waits for the display: not at all, for each of its refreshes, or for a
  ///  refresh unless the frame is already late
  public enum VSyncMode : int
  {
    Off = 0,
    On = 1,
    Adaptive = 2,
  }

  /// what a display can be set to for a window that is the whole of it. one of no size
  ///  is the desktop's own
  public struct DisplayMode
  {
    public int Width;
    public int Height;
    public float RefreshRate;

    public override string ToString()
    {
      return $"{Width}x{Height} at {RefreshRate} Hz";
    }
  }

  /// the window a game is in. in the editor the game has the Game View and not the
  ///  window: what is read is the Game View's or the editor's, and what is set changes
  ///  nothing and says so once in the log. the events "window.resized" (width, height)
  ///  and "window.focus-changed" (focused) tell of a change
  public static class Window
  {
    [NativeFunction("WindowGetVSync")]
    internal static unsafe delegate* unmanaged[Cdecl]<int> NativeGetVSync;
    [NativeFunction("WindowSetVSync")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeSetVSync;
    [NativeFunction("WindowGetFrameLimit")]
    internal static unsafe delegate* unmanaged[Cdecl]<int> NativeGetFrameLimit;
    [NativeFunction("WindowSetFrameLimit")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeSetFrameLimit;
    [NativeFunction("WindowGetRenderScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetRenderScale;
    [NativeFunction("WindowSetRenderScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<float, NativeBool32> NativeSetRenderScale;
    [NativeFunction("WindowDisplayCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<int> NativeDisplayCount;
    [NativeFunction("WindowGetDisplay")]
    internal static unsafe delegate* unmanaged[Cdecl]<int> NativeGetDisplay;
    [NativeFunction("WindowSetDisplay")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeSetDisplay;
    [NativeFunction("WindowDisplayName")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, byte*> NativeDisplayName;
    [NativeFunction("WindowDisplayModeCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int> NativeDisplayModeCount;
    [NativeFunction("WindowDisplayMode")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, int*, float*, NativeBool32> NativeDisplayMode;
    [NativeFunction("WindowSetFullscreenMode")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, float, NativeBool32> NativeSetFullscreenMode;

    /// Adaptive is taken as On by a driver that has no such thing
    public static VSyncMode VSync
    {
      get { unsafe { return (VSyncMode)NativeGetVSync(); } }
      set { unsafe { NativeSetVSync((int)value); } }
    }

    /// frames a second the game is held to. 0 is no limit
    public static int FrameLimit
    {
      get { unsafe { return NativeGetFrameLimit(); } }
      set { unsafe { NativeSetFrameLimit(value); } }
    }

    /// the scene's share of the window's size, 0.25 to 1: it is drawn that much smaller
    ///  and drawn up to the window, and the game's UI stays the window's size. in the
    ///  editor, 1
    public static float RenderScale
    {
      get { unsafe { return NativeGetRenderScale(); } }
      set { unsafe { NativeSetRenderScale(value); } }
    }

    /// how many displays the machine has. each is named by its place, from 0
    public static int DisplayCount
    {
      get { unsafe { return NativeDisplayCount(); } }
    }

    /// which display the window is on. set, the window goes to the middle of that one
    public static int Display
    {
      get { unsafe { return NativeGetDisplay(); } }
      set { unsafe { NativeSetDisplay(value); } }
    }

    /// empty for a display there is none of
    public static string DisplayName(int display)
    {
      unsafe { return Utf8Arg.Read(NativeDisplayName(display)); }
    }

    public static DisplayMode[] DisplayModes(int display)
    {
      unsafe
      {
        int count = NativeDisplayModeCount(display);
        var modes = new DisplayMode[Math.Max(count, 0)];
        int* size = stackalloc int[2];
        float refresh_rate = 0f;
        for (int i = 0; i < modes.Length; i++)
        {
          if (NativeDisplayMode(display, i, size, &refresh_rate))
          {
            modes[i] = new DisplayMode { Width = size[0], Height = size[1], RefreshRate = refresh_rate };
          }
        }
        return modes;
      }
    }

    /// full screen at the mode of the window's display nearest to this one. a mode of
    ///  no size is the desktop's own, which is what Fullscreen = true alone gives
    public static bool SetFullscreenMode(DisplayMode mode)
    {
      unsafe { return NativeSetFullscreenMode(mode.Width, mode.Height, mode.RefreshRate); }
    }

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
