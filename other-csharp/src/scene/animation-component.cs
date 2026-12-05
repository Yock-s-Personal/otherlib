using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  [NativeComponent("animation_component")]
  public class AnimationComponent : Component
  {
    [NativeFunction("GetAnimationClipPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGetAnimationClipPath;
    [NativeFunction("SetAnimationClipPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeSetAnimationClipPath;
    [NativeFunction("AnimationLength")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeLength;
    [NativeFunction("GetAnimationGraphPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGetGraphPath;
    [NativeFunction("SetAnimationGraphPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeSetGraphPath;
    [NativeFunction("AnimationGraphSet")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, float, NativeBool32> NativeGraphSet;
    [NativeFunction("AnimationGraphValue")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, float*, NativeBool32> NativeGraphValue;
    [NativeFunction("AnimationGraphGoTo")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, float, NativeBool32> NativeGraphGoTo;
    [NativeFunction("AnimationGraphState")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGraphState;
    [NativeFunction("AnimationGraphProgress")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, float> NativeGraphProgress;
    [NativeFunction("AnimationGraphInTransition")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32> NativeGraphInTransition;

    public AnimationComponent(ulong object_id)
      : base(object_id)
    {
    }

    /// clips are assets: the property is the .oanim path ("" = play EmbeddedClip from
    /// the model's own clips instead).
    public string Clip {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeGetAnimationClipPath(ObjectId));
        }
      }
      set
      {
        unsafe
        {
          using var value_utf8 = new Utf8Arg(value ?? "", stackalloc byte[Utf8Arg.StackSize]);
          NativeSetAnimationClipPath(ObjectId, value_utf8.Pointer);
        }
      }
    }

    /// the clip, from one a script holds; null for none
    [NativeField("animation_asset_id")]
    public AssetHold? ClipAsset { set => SetAsset(value); }

    /// name of a clip embedded in this object's model; only consulted while Clip is "".
    [NativeField("clip_name")]
    public string EmbeddedClip { get => GetNativeString(); set => SetNativeString(value); }

    [NativeField("playing")]
    public bool Playing { get => GetBool(); set => SetBool(value); }
    [NativeField("looping")]
    public bool Looping { get => GetBool(); set => SetBool(value); }
    [NativeField("speed")]
    public float Speed { get => GetF32(); set => SetF32(value); }
    /// seconds into the clip; writable for scrubbing.
    [NativeField("time")]
    public float Time { get => GetF32(); set => SetF32(value); }

    /// how long its clip is, in seconds. 0 while the clip is not known.
    public float Length {
      get
      {
        unsafe { return NativeLength(ObjectId); }
      }
    }

    /// play an embedded clip by name from the start.
    public void Play(string name)
    {
      Clip = "";
      EmbeddedClip = name ?? "";
      Time = 0f;
      Playing = true;
    }

    /// play the clip it has from the start.
    public void Play()
    {
      Time = 0f;
      Playing = true;
    }

    /// it stands in the pose it is in. nothing is told to have finished.
    public void Stop() => Playing = false;

    /// the graph, by its path ("" = none). with a graph, its states play the clips and
    /// the clip's own members above are not used.
    public string Graph {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeGetGraphPath(ObjectId));
        }
      }
      set
      {
        unsafe
        {
          using var value_utf8 = new Utf8Arg(value ?? "", stackalloc byte[Utf8Arg.StackSize]);
          NativeSetGraphPath(ObjectId, value_utf8.Pointer);
        }
      }
    }

    /// the graph, from one a script holds; null for none
    [NativeField("graph_asset_id")]
    public AssetHold? GraphAsset { set => SetAsset(value); }

    /// a number of its graph set by its name; a whole number is rounded. false, and
    /// nothing set, with no graph running or no parameter of that name.
    public bool SetNumber(string parameter, float value) => SetValue(parameter, value);

    /// a number of its graph. 0 with no graph running or no parameter of that name.
    public float Number(string parameter)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(parameter ?? "", stackalloc byte[Utf8Arg.StackSize]);
        float value = 0f;
        return NativeGraphValue(ObjectId, name_utf8.Pointer, &value) ? value : 0f;
      }
    }

    /// a flag of its graph set by its name. false with no graph running or no such flag.
    public bool SetFlag(string parameter, bool value) => SetValue(parameter, value ? 1f : 0f);

    /// a flag of its graph, and whether a trigger is still up.
    public bool Flag(string parameter) => Number(parameter) != 0f;

    /// a trigger of its graph raised: it stays up until a transition uses it.
    public bool Trigger(string parameter) => SetValue(parameter, 1f);

    /// the name of the state its graph is in; "" with no graph running. during a
    /// transition it is the state being left.
    public string State {
      get
      {
        unsafe { return Utf8Arg.Read(NativeGraphState(ObjectId)); }
      }
    }

    /// how far through its state it is, from 0 to 1.
    public float StateProgress {
      get
      {
        unsafe { return NativeGraphProgress(ObjectId); }
      }
    }

    /// whether its graph is between two states.
    public bool InTransition {
      get
      {
        unsafe { return NativeGraphInTransition(ObjectId); }
      }
    }

    /// to a state by its name over some seconds, whatever the graph's transitions say.
    /// false with no graph running or no state of that name.
    public bool GoTo(string state, float seconds = 0f)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(state ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeGraphGoTo(ObjectId, name_utf8.Pointer, seconds);
      }
    }

    private bool SetValue(string parameter, float value)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(parameter ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeGraphSet(ObjectId, name_utf8.Pointer, value);
      }
    }
  }
#nullable disable
}
