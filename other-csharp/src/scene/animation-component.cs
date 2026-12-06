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
    [NativeFunction("AnimationBoneCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int> NativeBoneCount;
    [NativeFunction("AnimationFindBone")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, int> NativeFindBone;
    [NativeFunction("AnimationBoneName")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, byte*> NativeBoneName;
    [NativeFunction("AnimationBoneParent")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, int> NativeBoneParent;
    [NativeFunction("AnimationBoneGet")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, NativeBool32, float*, NativeBool32> NativeBoneGet;
    [NativeFunction("AnimationBoneHold")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, int, float*, float, NativeBool32> NativeBoneHold;
    [NativeFunction("AnimationBoneRelease")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, NativeBool32> NativeBoneRelease;

    /// a bone's place as the engine gives and takes it: a position, a rotation, a scale
    private const int kPlaceNumbers = 10;
    private const int kHeldPosition = 1;
    private const int kHeldRotation = 2;
    private const int kHeldScale = 4;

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

    /// the clip, from one a script made of keys, applied first if it was not; null for
    /// none. it is played from the next pose on, in the frame it was made.
    public void UseClip(AnimationClip? clip)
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

    /// how many bones its model has. 0 while the model is not the object's yet, and for
    /// a model with none.
    public int BoneCount {
      get
      {
        unsafe { return NativeBoneCount(ObjectId); }
      }
    }

    /// the bone of that name, for the members below; -1 for none. a bone's number is its
    /// model's: it is found again for another model.
    public int FindBone(string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeFindBone(ObjectId, name_utf8.Pointer);
      }
    }

    /// "" for what is no bone.
    public string BoneName(int bone)
    {
      unsafe { return Utf8Arg.Read(NativeBoneName(ObjectId, bone)); }
    }

    /// the bone it hangs from; -1 for one that hangs from none, and for what is no bone.
    public int BoneParent(int bone)
    {
      unsafe { return NativeBoneParent(ObjectId, bone); }
    }

    /// where a bone is in the space of the bone it hangs from. in LateUpdate it is this
    /// frame's pose, in Update the frame before's, and before any pose the model's own.
    /// false for what is no bone.
    public bool GetBoneLocal(int bone, out Vec3 position, out Quaternion rotation, out Vec3 scale)
    {
      return GetBone(bone, false, out position, out rotation, out scale);
    }

    /// where a bone is in the world, as the object's own transform is.
    public bool GetBoneWorld(int bone, out Vec3 position, out Quaternion rotation, out Vec3 scale)
    {
      return GetBone(bone, true, out position, out rotation, out scale);
    }

    /// a bone turned as the script says, over what its clip or graph gives it, from the
    /// next pose until ClearBone. the rotation is in the space of the bone it hangs from.
    /// a weight of 0 is the animation's own and 1 all the script's. it works with no clip,
    /// and is not saved with the scene. false for what is no bone.
    public bool SetBoneRotation(int bone, Quaternion rotation, float weight = 1f)
    {
      return HoldBone(bone, kHeldRotation, Vec3.Zero, rotation, Vec3.Zero, weight);
    }

    /// a bone placed, turned and sized as the script says, held as SetBoneRotation holds
    /// a turn.
    public bool SetBoneLocal(int bone, Vec3 position, Quaternion rotation, Vec3 scale, float weight = 1f)
    {
      return HoldBone(bone, kHeldPosition | kHeldRotation | kHeldScale, position, rotation, scale, weight);
    }

    /// the bone is its clip's or graph's again. false for one that was not held.
    public bool ClearBone(int bone)
    {
      unsafe { return bone >= 0 && NativeBoneRelease(ObjectId, bone); }
    }

    /// every bone the script holds is let go.
    public void ClearBones()
    {
      unsafe { NativeBoneRelease(ObjectId, -1); }
    }

    private bool GetBone(int bone, bool in_world, out Vec3 position, out Quaternion rotation, out Vec3 scale)
    {
      unsafe
      {
        float* place = stackalloc float[kPlaceNumbers];
        bool found = NativeBoneGet(ObjectId, bone, in_world, place);
        position = new Vec3(place[0], place[1], place[2]);
        rotation = new Quaternion(place[3], place[4], place[5], place[6]);
        scale = new Vec3(place[7], place[8], place[9]);
        return found;
      }
    }

    private bool HoldBone(int bone, int parts, Vec3 position, Quaternion rotation, Vec3 scale, float weight)
    {
      unsafe
      {
        float* place = stackalloc float[kPlaceNumbers];
        place[0] = position.X;
        place[1] = position.Y;
        place[2] = position.Z;
        place[3] = rotation.X;
        place[4] = rotation.Y;
        place[5] = rotation.Z;
        place[6] = rotation.W;
        place[7] = scale.X;
        place[8] = scale.Y;
        place[9] = scale.Z;
        return NativeBoneHold(ObjectId, bone, parts, place, weight);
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
