using OtherCsBindings;

namespace Other.Editor
{
  public enum PlaybackState
  {
    Stopped = 0,
    Playing = 1,
    /// played and held: stop still puts back what the scene was before it was played
    Paused = 2,
  }

  /// playing the scene that is in the editor. stop puts the scene back as it was when play
  ///  was pressed: every object is made again, so one held from before is no longer alive
  public static unsafe class Playback
  {
    [NativeFunction("EditorPlaybackState")]
    internal static delegate* unmanaged[Cdecl]<int> NativeState;
    [NativeFunction("EditorPlaybackCommand")]
    internal static delegate* unmanaged[Cdecl]<int, void> NativeCommand;

    public static PlaybackState State => (PlaybackState)NativeState();

    public static void Play()
    {
      NativeCommand(0);
    }

    public static void Pause()
    {
      NativeCommand(1);
    }

    public static void Stop()
    {
      NativeCommand(2);
    }
  }

  /// the scene that is in the editor, as a file
  public static unsafe class EditorScene
  {
    [NativeFunction("EditorSceneSave")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeSave;
    [NativeFunction("EditorSceneSaveCopy")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeSaveCopy;

    /// writes the scene to the file it was loaded from. false when there is no scene, it
    ///  has no file, or the write failed; the log says which
    public static bool Save()
    {
      return NativeSave();
    }

    /// writes the scene as it is now to another file: an asset path, a path from the
    ///  project's folder, or a whole path on the disk. the scene in the editor stays the
    ///  one of its own file, and is no more saved than it was. false when there is no
    ///  scene or the write failed; the log says which
    public static bool SaveCopy(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return NativeSaveCopy(path_utf8.Pointer);
    }
  }
}
