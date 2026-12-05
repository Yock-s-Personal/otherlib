using System;
using Other;
using Other.Core;

/// sound and animation as C# has them, for the suite to put beside what Lua and a program
///  did. the scene it is asked in has a "Radio" and a "Bell" with an audio source each and
///  a "Walker" with an animation
public static class AudioProbe
{
  private static AssetHold sound;

  private static AudioSourceComponent Source(int which) => SceneObject.Find(which == 0 ? "Radio" : "Bell").GetComponent<AudioSourceComponent>();
  private static AnimationComponent Walker => SceneObject.Find("Walker").GetComponent<AnimationComponent>();

  /// 0 play, 1 pause, 2 resume, 3 stop, 4 its place set to the value
  public static int Do(int what, int which, float value)
  {
    AudioSourceComponent source = Source(which);
    switch (what)
    {
      case 0: source.Play(); return 1;
      case 1: source.Pause(); return 1;
      case 2: source.Resume(); return 1;
      case 3: source.Stop(); return 1;
      case 4: source.Time = value; return 1;
      default: return 0;
    }
  }

  /// 0 playing, 1 paused, 2 its place, 3 its clip's length
  public static float Read(int what, int which)
  {
    AudioSourceComponent source = Source(which);
    return what switch
    {
      0 => source.Playing ? 1f : 0f,
      1 => source.Paused ? 1f : 0f,
      2 => source.Time,
      _ => source.Length,
    };
  }

  /// 0 every sound stopped, 1 the clip held, 2 the clip played once at the pitch given,
  ///  3 the same outside the time scale, 4 the same on a bus there is none of, 5 a clip
  ///  that was never held
  public static int All(int what, float value)
  {
    switch (what)
    {
      case 0: Audio.StopAll(); return 1;
      case 1:
        sound = AssetHold.Load("heldassets://walk.oanim", AssetKind.Animation);
        return sound != null ? 1 : 0;
      case 2: return Audio.PlayOneShot(sound, new Vec3(1f, 2f, 3f), 0.5f, value) ? 1 : 0;
      case 3: return Audio.PlayOneShot(sound, new Vec3(1f, 2f, 3f), 0.5f, value, Audio.SfxBus, true) ? 1 : 0;
      case 4: return Audio.PlayOneShot(sound, Vec3.Zero, 1f, value, 9) ? 1 : 0;
      default: return Audio.PlayOneShot((AssetHold)null, Vec3.Zero) ? 1 : 0;
    }
  }

  /// 0 the music bus's volume set, 1 the music bus put outside the time scale or back in
  public static int Bus(int what, float value)
  {
    switch (what)
    {
      case 0: Audio.SetBusVolume(Audio.MusicBus, value); return 1;
      case 1: Audio.SetBusIgnoresTimeScale(Audio.MusicBus, value != 0f); return 1;
      default: return 0;
    }
  }

  /// 0 the music bus's volume, 1 whether music is outside the time scale, 2 whether UI is
  public static float BusRead(int what)
  {
    return what switch
    {
      0 => Audio.GetBusVolume(Audio.MusicBus),
      1 => Audio.BusIgnoresTimeScale(Audio.MusicBus) ? 1f : 0f,
      _ => Audio.BusIgnoresTimeScale(Audio.UiBus) ? 1f : 0f,
    };
  }

  /// 0 played from its start, 1 the clip "Run" of its model played, 2 stopped, 3 its
  ///  place set to the value
  public static int Animate(int what, float value)
  {
    AnimationComponent walker = Walker;
    switch (what)
    {
      case 0: walker.Play(); return 1;
      case 1: walker.Play("Run"); return 1;
      case 2: walker.Stop(); return 1;
      case 3: walker.Time = value; return 1;
      default: return 0;
    }
  }

  /// its graph. 0 the number "pace" set to the value, 1 the flag "armed" set by whether the
  ///  value is 0, 2 the trigger "jump" raised, 3 sent to the state "run" over the value's
  ///  seconds, 4 a number it has not set, 5 sent to a state it has not, 6 the graph taken
  ///  from it by its path, 7 given back by its path, 8 given from one a script holds
  public static int Graph(int what, float value)
  {
    AnimationComponent walker = Walker;
    switch (what)
    {
      case 0: return walker.SetNumber("pace", value) ? 1 : 0;
      case 1: return walker.SetFlag("armed", value != 0f) ? 1 : 0;
      case 2: return walker.Trigger("jump") ? 1 : 0;
      case 3: return walker.GoTo("run", value) ? 1 : 0;
      case 4: return walker.SetNumber("nothing", value) ? 1 : 0;
      case 5: return walker.GoTo("nowhere", value) ? 1 : 0;
      case 6: walker.Graph = ""; return walker.Graph == "" ? 1 : 0;
      case 7: walker.Graph = "heldassets://walker.oass"; return walker.Graph.EndsWith("walker.oass") ? 1 : 0;
      case 8:
        using (AssetHold held = AssetHold.Load("heldassets://walker.oass", AssetKind.AnimationGraph))
        {
          walker.GraphAsset = held;
          return held != null && walker.Graph.EndsWith("walker.oass") ? 1 : 0;
        }
      default: return 0;
    }
  }

  /// its graph. 0 the number "pace", 1 the flag "armed", 2 the trigger "jump", 3 how far
  ///  through its state, 4 in a transition, 5 in the state "idle", 6 in the state "run",
  ///  7 in no state
  public static float GraphSays(int what)
  {
    AnimationComponent walker = Walker;
    return what switch
    {
      0 => walker.Number("pace"),
      1 => walker.Flag("armed") ? 1f : 0f,
      2 => walker.Flag("jump") ? 1f : 0f,
      3 => walker.StateProgress,
      4 => walker.InTransition ? 1f : 0f,
      5 => walker.State == "idle" ? 1f : 0f,
      6 => walker.State == "run" ? 1f : 0f,
      _ => walker.State == "" ? 1f : 0f,
    };
  }

  /// 0 its clip's length, 1 its place, 2 playing
  public static float Animation(int what)
  {
    AnimationComponent walker = Walker;
    return what switch
    {
      0 => walker.Length,
      1 => walker.Time,
      _ => walker.Playing ? 1f : 0f,
    };
  }
}
