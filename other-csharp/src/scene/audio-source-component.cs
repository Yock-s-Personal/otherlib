using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  [NativeComponent("audio_source_component")]
  public class AudioSourceComponent : Component
  {
    [NativeFunction("GetAudioClipPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGetAudioClipPath;
    [NativeFunction("SetAudioClipPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeSetAudioClipPath;
    [NativeFunction("AudioSourceGetTime")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeGetTime;
    [NativeFunction("AudioSourceSetTime")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float, void> NativeSetTime;
    [NativeFunction("AudioSourceLength")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeLength;

    public AudioSourceComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// clips are assets: the property is the .wav/.mp3 path ("" = no clip).
    public string Clip {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeGetAudioClipPath(ObjectId));
        }
      }
      set
      {
        unsafe
        {
          using var value_utf8 = new Utf8Arg(value ?? "", stackalloc byte[Utf8Arg.StackSize]);
          NativeSetAudioClipPath(ObjectId, value_utf8.Pointer);
        }
      }
    }

    /// the clip, from one a script holds; null for none
    [NativeField("clip_asset_id")]
    public AssetHold? ClipAsset { set => SetAsset(value); }

    /// the clip, from a sound a script made, applied first if it was not; null for none.
    /// what is changed in the sound afterwards is heard once the sound is applied.
    public void UseClip(AudioClip? clip)
    {
      if (clip == null)
      {
        Clip = "";
        return;
      }
      if (clip.Applied || clip.Apply())
      {
        Clip = clip.Path;
      }
    }

    /// desired state: set true to play. flips back to false when a non-looping
    /// voice finishes - poll it to detect completion.
    [NativeField("playing")]
    public bool Playing { get => GetBool(); set => SetBool(value); }
    /// held where it is and not heard; it goes on from there when this is taken off.
    [NativeField("paused")]
    public bool Paused { get => GetBool(); set => SetBool(value); }
    [NativeField("looping")]
    public bool Looping { get => GetBool(); set => SetBool(value); }
    /// on: it keeps its own speed whatever the scene's time scale is, and is not held
    /// when the scene's time stands still.
    [NativeField("ignore_time_scale")]
    public bool IgnoreTimeScale { get => GetBool(); set => SetBool(value); }
    /// multiplier over the clip's authored default gain.
    [NativeField("volume")]
    public float Volume { get => GetF32(); set => SetF32(value); }
    [NativeField("pitch")]
    public float Pitch { get => GetF32(); set => SetF32(value); }
    /// Audio.Bus values: Master = 0, Music = 1, Sfx = 2, Ui = 3.
    [NativeField("bus")]
    public uint Bus { get => GetU32(); set => SetU32(value); }
    /// false = 2D (ui/music): no attenuation or positional panning.
    [NativeField("spatial")]
    public bool Spatial { get => GetBool(); set => SetBool(value); }
    [NativeField("min_distance")]
    public float MinDistance { get => GetF32(); set => SetF32(value); }
    [NativeField("max_distance")]
    public float MaxDistance { get => GetF32(); set => SetF32(value); }
    [NativeField("doppler_factor")]
    public float DopplerFactor { get => GetF32(); set => SetF32(value); }

    /// where it has got to in its clip, in seconds. setting it moves a sound that is
    /// playing, and is where one that is not yet playing begins.
    public float Time {
      get
      {
        unsafe { return NativeGetTime(ObjectId); }
      }
      set
      {
        unsafe { NativeSetTime(ObjectId, value); }
      }
    }

    /// how long its clip is, in seconds. 0 while the clip is not loaded.
    public float Length {
      get
      {
        unsafe { return NativeLength(ObjectId); }
      }
    }

    /// a source that is played is not paused. after Stop it begins at its start.
    public void Play()
    {
      Paused = false;
      Playing = true;
    }

    public void Stop()
    {
      Playing = false;
      Paused = false;
    }

    public void Pause() => Paused = true;
    public void Resume() => Paused = false;
  }
#nullable disable
}
