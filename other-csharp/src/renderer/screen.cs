using System;
using OtherCsBindings;

namespace Other
{
  /// the game's picture as it is drawn: the scene and the game's UI. in the editor it is
  ///  the Game View's, in a game the window's, and a window a tool draws over it is not
  ///  in it
  public static unsafe class Screen
  {
    [NativeFunction("ScreenCapture")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeCapture;
    [NativeFunction("ScreenCapturing")]
    internal static delegate* unmanaged[Cdecl]<int> NativeCapturing;

    /// writes the picture of the frame it is asked in as a PNG, at a path
    ///  Assets.WriteBytes writes by. the frame does not wait for it: the file is written
    ///  a few frames later, the log says when, and Capturing counts down. false, with why
    ///  in the log, for a path that leads nowhere, and where nothing is drawn
    public static bool Capture(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return NativeCapture(path_utf8.Pointer);
    }

    /// how many pictures are asked and not yet written
    public static int Capturing => NativeCapturing();
  }
}
