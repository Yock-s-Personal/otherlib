using OtherCsBindings;

namespace Other.Editor
{
  /// handing a file to the system the editor runs on
  public static unsafe class Shell
  {
    [NativeFunction("EditorShowInFileExplorer")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeShowInFileExplorer;
    [NativeFunction("EditorOpenWithSystem")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeOpenWithSystem;

    /// the system's file explorer with that file picked out in its folder; a folder is
    ///  opened itself. false when it is not there, or the system has no such thing the
    ///  engine knows
    public static bool ShowInFileExplorer(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return NativeShowInFileExplorer(path_utf8.Pointer);
    }

    /// opens a file with whatever the system opens its kind with. false when it is not
    ///  there, or nothing took it
    public static bool Open(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return NativeOpenWithSystem(path_utf8.Pointer);
    }
  }
}
