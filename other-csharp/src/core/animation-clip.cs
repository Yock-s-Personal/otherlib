using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using OtherCsBindings;

namespace Other
{
  /// an animation clip a script makes: keys that place, turn and size a model's bones, by
  ///  their names, at times in seconds. they are kept here, and Apply gives them to the
  ///  engine. its name is its asset: made again under a name it is the same clip with the
  ///  new keys, and what plays it goes on with them. between two keys a bone goes evenly
  ///  from one to the other, and a bone or a part of one with no key is as its model has it
  public sealed unsafe class AnimationClip
  {
    [NativeFunction("AnimationClipPath")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativePath;
    [NativeFunction("AnimationClipApply")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, byte*, void*, int, ulong> NativeApply;
    [NativeFunction("AnimationClipRelease")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeRelease;
    [NativeFunction("AnimationClipSave")]
    internal static delegate* unmanaged[Cdecl]<byte*, float, byte*, void*, int, byte*, byte*> NativeSave;

    /// a key as the engine reads it: which of the bones named, which part of it, when, and
    ///  the value, of which a position and a scale leave the last number unused
    [StructLayout(LayoutKind.Sequential)]
    private struct Key
    {
      public int bone;
      public int part;
      public float time;
      public float x;
      public float y;
      public float z;
      public float w;
    }

    private const int kPosition = 0;
    private const int kRotation = 1;
    private const int kScale = 2;

    private readonly List<string> bones = new List<string>();
    private readonly Dictionary<string, int> bone_numbers = new Dictionary<string, int>();
    private readonly List<Key> keys = new List<Key>();
    private float last_key;
    private ulong asset_id;

    /// with no key until one is added
    public AnimationClip(string name)
    {
      if (string.IsNullOrEmpty(name))
      {
        throw new ArgumentException("An animation clip has a name.", nameof(name));
      }
      Name = name;
    }

    public string Name { get; }

    /// how long it is, in seconds. 0, as it is until it is set, is to its last key. the
    ///  clip's from the next Apply
    public float Duration { get; set; }
    /// how long it is as it would be applied now
    public float Length => Duration > 0f ? Duration : last_key;
    public int KeyCount => keys.Count;

    /// where a bone is at a time, in the space of the bone it hangs from, as
    ///  AnimationComponent.GetBoneLocal reads it. keys may be added in any order
    public void AddPositionKey(string bone, float time, Vec3 position)
    {
      Add(bone, kPosition, time, position.X, position.Y, position.Z, 0f);
    }

    public void AddRotationKey(string bone, float time, Quaternion rotation)
    {
      Add(bone, kRotation, time, rotation.X, rotation.Y, rotation.Z, rotation.W);
    }

    public void AddScaleKey(string bone, float time, Vec3 scale)
    {
      Add(bone, kScale, time, scale.X, scale.Y, scale.Z, 0f);
    }

    /// every key is gone from here. the engine's clip is as it was until the next Apply
    public void Clear()
    {
      bones.Clear();
      bone_numbers.Clear();
      keys.Clear();
      last_key = 0f;
    }

    /// what an animation's Clip takes for it. it is the same before the clip is applied
    ///  as after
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

    /// the engine has the clip, as it is now, when this returns: an animation given it
    ///  plays it from its next pose. applied again, what plays it goes on with the new
    ///  keys from the time it had got to. false with no key, and where nothing is drawn
    public bool Apply()
    {
      if (keys.Count == 0)
      {
        return false;
      }
      using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
      using var bones_utf8 = new Utf8Arg(string.Join('\n', bones), stackalloc byte[Utf8Arg.StackSize]);
      ulong made = 0;
      fixed (Key* from = CollectionsMarshal.AsSpan(keys))
      {
        made = NativeApply(name_utf8.Pointer, Duration, bones_utf8.Pointer, from, keys.Count);
      }
      if (made == 0)
      {
        return false;
      }
      asset_id = made;
      return true;
    }

    /// the engine lets it go, and what was playing it stands as its model was made. its
    ///  keys stay here: Apply makes it again
    public void Release()
    {
      if (asset_id != 0)
      {
        NativeRelease(asset_id);
        asset_id = 0;
      }
    }

    /// writes the keys kept here as a clip's file (.oanim), at a path Assets.WriteBytes
    ///  writes by. the engine's clip is not made or changed by it. empty when it was
    ///  written; otherwise why it was not
    public string Save(string path)
    {
      if (keys.Count == 0)
      {
        return "The clip has no keys.";
      }
      using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
      using var bones_utf8 = new Utf8Arg(string.Join('\n', bones), stackalloc byte[Utf8Arg.StackSize]);
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      string why;
      fixed (Key* from = CollectionsMarshal.AsSpan(keys))
      {
        why = Utf8Arg.Read(NativeSave(name_utf8.Pointer, Duration, bones_utf8.Pointer, from, keys.Count, path_utf8.Pointer));
      }
      if (why.Length == 0)
      {
        Assets.Refresh();
      }
      return why;
    }

    private void Add(string bone, int part, float time, float x, float y, float z, float w)
    {
      if (string.IsNullOrEmpty(bone) || bone.Contains('\n'))
      {
        throw new ArgumentException("A key names the bone it is for.", nameof(bone));
      }
      if (!(time >= 0f) || float.IsInfinity(time))
      {
        throw new ArgumentOutOfRangeException(nameof(time), $"A key is at a time from 0 on, not {time}.");
      }
      if (!bone_numbers.TryGetValue(bone, out int number))
      {
        number = bones.Count;
        bones.Add(bone);
        bone_numbers.Add(bone, number);
      }
      keys.Add(new Key { bone = number, part = part, time = time, x = x, y = y, z = z, w = w });
      last_key = MathF.Max(last_key, time);
    }
  }
}
