using System;
using Other;
using Other.Core;

/// the scene's time as a script reads and sets it, for the suite to put beside what Lua
///  and a program were given
public static class TimeProbe
{
  public static float Delta() { return Time.DeltaTime; }
  public static float UnscaledDelta() { return Time.UnscaledDeltaTime; }
  public static float FixedStep() { return Time.FixedDeltaTime; }
  public static float SceneTime() { return Time.SceneTime; }
  public static float Scale() { return Time.TimeScale; }
  public static int Paused() { return Time.Paused ? 1 : 0; }

  /// what the scale is after it was asked for: a number that is refused leaves the old one
  public static float SetScale(float wanted)
  {
    Time.TimeScale = wanted;
    return Time.TimeScale;
  }

  public static int SetPaused(int paused)
  {
    Time.Paused = paused != 0;
    return Time.Paused ? 1 : 0;
  }
}
