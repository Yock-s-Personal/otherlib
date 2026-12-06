using System;
using OtherCsBindings;

namespace Other
{
  /// a sound a script makes. its samples are kept here, one number from -1 to 1 for each
  ///  channel of each frame, a frame after another, and Apply gives them to the engine. its
  ///  name is its asset: made again under a name it is the same sound with the new samples,
  ///  and what was playing it is stopped, a source that plays beginning it from its start.
  ///  it is a whole sound, and not a way to feed samples to one that is playing
  public sealed unsafe class AudioClip
  {
    [NativeFunction("AudioClipPath")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativePath;
    [NativeFunction("AudioClipApply")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, int, float*, int, float, int, int, ulong> NativeApply;
    [NativeFunction("AudioClipReadFile")]
    internal static delegate* unmanaged[Cdecl]<byte*, int*, int*, int*, NativeBool32> NativeReadFile;
    [NativeFunction("AudioClipTakeRead")]
    internal static delegate* unmanaged[Cdecl]<float*, int, void> NativeTakeRead;
    [NativeFunction("AudioClipRelease")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeRelease;

    /// more than any sound file has
    private const int kMostChannels = 8;

    private readonly float[] samples;
    private ulong asset_id;

    /// silent until its samples are set. sample_rate is how many frames are a second
    public AudioClip(string name, int channels, int sample_rate, int frames)
    {
      if (string.IsNullOrEmpty(name))
      {
        throw new ArgumentException("A sound has a name.", nameof(name));
      }
      if (channels <= 0 || channels > kMostChannels)
      {
        throw new ArgumentOutOfRangeException(nameof(channels), $"A sound has from 1 to {kMostChannels} channels, not {channels}.");
      }
      if (sample_rate <= 0 || frames <= 0)
      {
        throw new ArgumentOutOfRangeException(nameof(frames), $"A sound of {frames} frames at {sample_rate} a second has no length.");
      }
      Name = name;
      Channels = channels;
      SampleRate = sample_rate;
      Frames = frames;
      samples = new float[(long)frames * channels];
    }

    /// a sound of its own with the samples of a sound file, which is read whole while the
    ///  call waits. the path is read as any asset path is: it may name a mount. the file's
    ///  own sound, if it is loaded, is another and is not changed. null, with why in the
    ///  log, when there is no sound there
    public static AudioClip? FromFile(string name, string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      int channels = 0;
      int sample_rate = 0;
      int frames = 0;
      bool read = NativeReadFile(path_utf8.Pointer, &channels, &sample_rate, &frames);
      if (!read)
      {
        return null;
      }
      var made = new AudioClip(name, channels, sample_rate, frames);
      fixed (float* into = made.samples)
      {
        NativeTakeRead(into, made.samples.Length);
      }
      return made;
    }

    public string Name { get; }
    public int Channels { get; }
    /// how many frames are a second
    public int SampleRate { get; }
    /// a frame is one sample for each channel
    public int Frames { get; }
    /// in seconds
    public float Length => (float)Frames / SampleRate;

    /// how loud it is: every source's volume is multiplied by it. the sound's from the
    ///  next Apply, as the loop is
    public float Gain { get; set; } = 1f;
    /// the part a looping source goes round, in frames. an end of 0 is the sound's end, and
    ///  both at 0 is all of it. the sound is played from its first frame either way
    public int LoopStart { get; set; }
    public int LoopEnd { get; set; }

    /// what an audio source's Clip, Audio.PlayOneShot or any other place a sound is named
    ///  takes for it. it is the same before the sound is applied as after
    public string Path
    {
      get
      {
        using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        return Utf8Arg.Read(NativePath(name_utf8.Pointer));
      }
    }

    /// the asset the engine holds it as. 0 until it is applied, and after Release
    public ulong AssetId => asset_id;
    public bool Applied => asset_id != 0;

    /// every sample: the channels of the first frame, then of the next. what is written
    ///  here is the sound's at the next Apply
    public Span<float> Samples => samples;

    public float GetSample(int frame, int channel)
    {
      return samples[Offset(frame, channel)];
    }

    public void SetSample(int frame, int channel, float value)
    {
      samples[Offset(frame, channel)] = value;
    }

    /// the engine has the sound, as it is now, when this returns: it can be played in the
    ///  same frame. applied again, what was playing it is stopped. false where no sound
    ///  runs
    public bool Apply()
    {
      using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
      ulong made = 0;
      fixed (float* from = samples)
      {
        made = NativeApply(name_utf8.Pointer, Channels, SampleRate, from, Frames, Gain, LoopStart, LoopEnd);
      }
      if (made == 0)
      {
        return false;
      }
      asset_id = made;
      return true;
    }

    /// the engine lets it go, and what was playing it is stopped. its samples stay here:
    ///  Apply makes it again
    public void Release()
    {
      if (asset_id != 0)
      {
        NativeRelease(asset_id);
        asset_id = 0;
      }
    }

    /// writes the samples kept here as a sound file (.wav), at a path Assets.WriteBytes
    ///  writes by. Gain and the loop are the clip's and are not in the file. empty when
    ///  it was written; otherwise why it was not
    public string Save(string path)
    {
      return Assets.WriteBytes(path, FileEncoders.Wav(samples, Channels, SampleRate));
    }

    private int Offset(int frame, int channel)
    {
      if (frame < 0 || frame >= Frames || channel < 0 || channel >= Channels)
      {
        throw new ArgumentOutOfRangeException(nameof(frame), $"Frame {frame}, channel {channel} is not inside a sound of {Frames} frames and {Channels} channels.");
      }
      return frame * Channels + channel;
    }
  }
}
