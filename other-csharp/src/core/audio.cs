using System;
using OtherCsBindings;

namespace Other
{
  /// engine-level audio: fire-and-forget one-shots and bus volumes. per-object
  /// playback lives on AudioSourceComponent.
  public static class Audio
  {
    public const uint MasterBus = 0;
    public const uint MusicBus = 1;
    public const uint SfxBus = 2;
    public const uint UiBus = 3;

    [NativeFunction("AudioPlayOneShot")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float, float, float, float, float, uint, NativeBool32, void> NativePlayOneShot;
    [NativeFunction("AudioPlayOneShotAsset")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, float*, float, float, uint, NativeBool32, NativeBool32> NativePlayOneShotAsset;
    [NativeFunction("AudioStopAll")]
    internal static unsafe delegate* unmanaged[Cdecl]<void> NativeStopAll;
    [NativeFunction("AudioBusIgnoresTimeScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<uint, NativeBool32> NativeBusIgnoresTimeScale;
    [NativeFunction("AudioSetBusIgnoresTimeScale")]
    internal static unsafe delegate* unmanaged[Cdecl]<uint, NativeBool32, void> NativeSetBusIgnoresTimeScale;
    [NativeFunction("AudioSetBusVolume")]
    internal static unsafe delegate* unmanaged[Cdecl]<uint, float, void> NativeSetBusVolume;
    [NativeFunction("AudioGetBusVolume")]
    internal static unsafe delegate* unmanaged[Cdecl]<uint, float> NativeGetBusVolume;
    [NativeFunction("AudioClipLength")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float> NativeClipLength;

    /// best effort: the clip must be a loaded AUDIO asset (scene-referenced clips
    /// are; a first-ever call may only kick the load and stay silent).
    /// ignore_time_scale: it keeps its own speed whatever the scene's time scale is.
    public static void PlayOneShot(string clip, Vec3 position, float volume = 1f, float pitch = 1f, uint bus = SfxBus, bool ignore_time_scale = false)
    {
      unsafe
      {
        using var clip_utf8 = new Utf8Arg(clip ?? "", stackalloc byte[Utf8Arg.StackSize]);
        NativePlayOneShot(clip_utf8.Pointer, position.X, position.Y, position.Z, volume, pitch, bus, ignore_time_scale);
      }
    }

    /// a clip a script holds. false when nothing was played: it is not loaded yet.
    public static bool PlayOneShot(AssetHold clip, Vec3 position, float volume = 1f, float pitch = 1f, uint bus = SfxBus, bool ignore_time_scale = false)
    {
      if (clip == null || clip.Id == 0)
      {
        return false;
      }
      unsafe
      {
        float* at = stackalloc float[3] { position.X, position.Y, position.Z };
        return NativePlayOneShotAsset(clip.Id, at, volume, pitch, bus, ignore_time_scale);
      }
    }

    /// a sound a script made, applied first if it was not. false when nothing was played.
    public static bool PlayOneShot(AudioClip clip, Vec3 position, float volume = 1f, float pitch = 1f, uint bus = SfxBus, bool ignore_time_scale = false)
    {
      if (clip == null || !(clip.Applied || clip.Apply()))
      {
        return false;
      }
      unsafe
      {
        float* at = stackalloc float[3] { position.X, position.Y, position.Z };
        return NativePlayOneShotAsset(clip.AssetId, at, volume, pitch, bus, ignore_time_scale);
      }
    }

    /// how long a sound is, in seconds, by its path: a sound file's, or an AudioClip's
    /// Path. a file's load is begun if it was not, and this is 0 until it is loaded.
    public static float ClipLength(string clip)
    {
      unsafe
      {
        using var clip_utf8 = new Utf8Arg(clip ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeClipLength(clip_utf8.Pointer);
      }
    }

    /// every sound of the scene, and the ones played once. every source is left not
    /// playing, and none of them is told to have finished.
    public static void StopAll()
    {
      unsafe { NativeStopAll(); }
    }

    /// a bus whose sounds keep their own speed whatever the scene's time scale is. the
    /// UI bus is one as it stands. lasts for as long as the scene plays.
    public static bool BusIgnoresTimeScale(uint bus)
    {
      unsafe { return NativeBusIgnoresTimeScale(bus); }
    }

    public static void SetBusIgnoresTimeScale(uint bus, bool ignores)
    {
      unsafe { NativeSetBusIgnoresTimeScale(bus, ignores); }
    }

    public static void SetBusVolume(uint bus, float volume)
    {
      unsafe { NativeSetBusVolume(bus, volume); }
    }

    public static float GetBusVolume(uint bus)
    {
      unsafe { return NativeGetBusVolume(bus); }
    }
  }
}
