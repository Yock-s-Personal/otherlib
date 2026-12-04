using System;
using OtherCsBindings;

namespace Other.Core
{
  /// the clock, as a script reads it. a scene that plays has a time of its own, which runs
  ///  by TimeScale beside the real one; the engine's is the driver's own, the same whether
  ///  or not the driver draws a UI
  public static class Time
  {
    [NativeFunction("TimeGetDeltaTime")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetDeltaTime;
    [NativeFunction("TimeGetUnscaledDeltaTime")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetUnscaledDeltaTime;
    [NativeFunction("TimeGetFixedStep")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetFixedStep;
    [NativeFunction("TimeGetSceneTime")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetSceneTime;
    [NativeFunction("TimeGetScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetScale;
    [NativeFunction("TimeSetScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<float, NativeBool32> NativeSetScale;
    [NativeFunction("TimeGetPaused")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativeGetPaused;
    [NativeFunction("TimeSetPaused")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32, NativeBool32> NativeSetPaused;
    [NativeFunction("TimeGetElapsedTime")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetElapsedTime;
    [NativeFunction("TimeGetFrameCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<Int64> NativeGetFrameCount;

    /// how long the scene is told the frame took, in seconds: the frame's real length by
    ///  TimeScale. 0 while the scene's time is paused. with no scene playing it is the real
    ///  length. what is not the game's, as an editor window's own count, reads
    ///  UnscaledDeltaTime: this one slows and stops with the scene
    public static float DeltaTime { get { unsafe { return NativeGetDeltaTime(); } } }
    /// how long the frame took, whatever the scene's time does
    public static float UnscaledDeltaTime { get { unsafe { return NativeGetUnscaledDeltaTime(); } } }
    /// how long one step of physics is, and what FixedUpdate is told. the config's
    public static float FixedDeltaTime { get { unsafe { return NativeGetFixedStep(); } } }
    /// the scene's own clock: 0 as it begins to play, and moved by what it is told passed
    public static float SceneTime { get { unsafe { return NativeGetSceneTime(); } } }
    /// the frames' real lengths added up since the engine's loop began
    public static float ElapsedTime { get { unsafe { return NativeGetElapsedTime(); } } }
    /// how fast the playing scene's time runs beside the real one, from 0 to 100. 1 as a
    ///  scene begins to play. physics takes steps of the same size, fewer or more; sounds
    ///  are lower or higher with it; the game UI and the editor do not move by it. setting
    ///  it with no scene playing, or outside its range, is refused and said in the log
    public static float TimeScale
    {
      get { unsafe { return NativeGetScale(); } }
      set { unsafe { NativeSetScale(value); } }
    }
    /// the scene's time held still, and TimeScale kept for when it is let go. scripts are
    ///  still called, and are told that no time passed
    public static bool Paused
    {
      get { unsafe { return NativeGetPaused(); } }
      set { unsafe { NativeSetPaused(value); } }
    }
    public static long FrameCount { get { unsafe { return NativeGetFrameCount(); } } }
    public static float FPS
    {
      get
      {
        float dt = DeltaTime;
        return dt > 0 ? 1.0f / dt : 0;
      }
    }
  }
}