using System;
using Other;
using Other.Core;

/// an asset a script loads and holds as C# has it, for the suite to put beside what Lua and
///  a program were given. the scene it is asked in has a "Walker" with a component of each
///  kind that has an asset, and the suite has mounted a folder with a clip and a material
public static class AssetApiProbe
{
  public const string kWalk = "heldassets://walk.oanim";
  public const string kHull = "heldassets://hull.oass";

  private static AssetHold walk;
  private static AssetHold hull;

  private static SceneObject Walker => SceneObject.Find("Walker");
  private static AssetHold Held(int which) => which == 0 ? walk : hull;

  /// 0 the clip, 1 the material; 2 the clip asked for as a texture and 3 a path that leads
  ///  nowhere, which are both refused. 1 when it is held
  public static int Load(int which)
  {
    switch (which)
    {
      case 0: walk = AssetHold.Load(kWalk, AssetKind.Animation); return walk != null ? 1 : 0;
      case 1: hull = AssetHold.Load(kHull, AssetKind.Material); return hull != null ? 1 : 0;
      case 2: return AssetHold.Load(kWalk, AssetKind.Texture) != null ? 1 : 0;
      default: return AssetHold.Load("heldassets://nothing.oanim", AssetKind.Animation) != null ? 1 : 0;
    }
  }

  public static int State(int which) => (int)Held(which).State;
  public static int Loaded(int which) => Held(which).Loaded ? 1 : 0;
  public static int Failed(int which) => Held(which).Failed ? 1 : 0;
  public static int PathIs(int which) => Held(which).Path == (which == 0 ? kWalk : kHull) ? 1 : 0;

  /// lets go, twice: the second does nothing. 1 when the hold then says it has nothing
  public static int Release(int which)
  {
    AssetHold held = Held(which);
    held.Release();
    held.Dispose();
    return held.Id == 0 && !held.Loaded && held.Path == "" ? 1 : 0;
  }

  /// 0 the clip on the animation, 1 the material on what is drawn, 2 and 3 those taken off
  ///  again; then what is refused: 4 the clip as the model, 5 as the sound, 6 as the texture,
  ///  7 as the font, 8 as the material, and 9 the material as the clip
  public static void Put(int what)
  {
    SceneObject walker = Walker;
    switch (what)
    {
      case 0: walker.GetComponent<AnimationComponent>().ClipAsset = walk; break;
      case 1: walker.GetComponent<RenderComponent>().MaterialAsset = hull; break;
      case 2: walker.GetComponent<AnimationComponent>().ClipAsset = null; break;
      case 3: walker.GetComponent<RenderComponent>().MaterialAsset = null; break;
      case 4: walker.GetComponent<RenderComponent>().ModelAsset = walk; break;
      case 5: walker.GetComponent<AudioSourceComponent>().ClipAsset = walk; break;
      case 6: walker.GetComponent<UIImage>().TextureAsset = walk; break;
      case 7: walker.GetComponent<UIText>().FontAsset = walk; break;
      case 8: walker.GetComponent<RenderComponent>().MaterialAsset = walk; break;
      default: walker.GetComponent<AnimationComponent>().ClipAsset = hull; break;
    }
  }

  /// the same two by their paths, as a script could before there was a hold. 1 when the
  ///  component then says the path it was given
  public static int PutPath(int what)
  {
    SceneObject walker = Walker;
    if (what == 0)
    {
      walker.GetComponent<AnimationComponent>().Clip = kWalk;
      return walker.GetComponent<AnimationComponent>().Clip == kWalk ? 1 : 0;
    }
    walker.GetComponent<RenderComponent>().Material = kHull;
    return walker.GetComponent<RenderComponent>().Material == kHull ? 1 : 0;
  }

  /// the material of what the Walker is drawn with, and the same one by its hold
  public static float Roughness() => Material.Of(Walker)?.GetFloat("roughness", -1f) ?? -2f;
  public static float HeldRoughness() => Material.Of(hull)?.GetFloat("roughness", -1f) ?? -2f;
  public static int SetRoughness(float value) => Material.Of(Walker)?.Set("roughness", value) == true ? 1 : 0;

  public static float Colour(int part)
  {
    Vec4 colour = Material.Of(Walker)?.GetVector("base_color", new Vec4(-1f, -1f, -1f, -1f)) ?? new Vec4(-2f, -2f, -2f, -2f);
    return part switch { 0 => colour.X, 1 => colour.Y, 2 => colour.Z, _ => colour.W };
  }

  public static int SetColour(float r, float g, float b, float a) => Material.Of(Walker)?.Set("base_color", new Vec4(r, g, b, a)) == true ? 1 : 0;

  /// a file read whole by its path: 0 the material's, 1 a path that leads nowhere. part 0
  ///  how many bytes it is, 1 what they add up to, 2 whether its text is those bytes. -1
  ///  when nothing was read
  public static int Read(int which, int part)
  {
    string path = which == 0 ? kHull : "heldassets://nothing.bin";
    byte[] bytes = Assets.ReadBytes(path);
    if (bytes == null)
    {
      return -1;
    }
    switch (part)
    {
      case 0: return bytes.Length;
      case 1:
        int sum = 0;
        foreach (byte one in bytes)
        {
          sum += one;
        }
        return sum;
      default: return Assets.ReadText(path) == System.Text.Encoding.UTF8.GetString(bytes) ? 1 : 0;
    }
  }

  /// the hold told to read its file again. 1 when it was
  public static int Reload(int which) => Held(which).Reload() ? 1 : 0;

  /// a mesh let go by its name: 0 the one the suite made, 1 one nothing was made under
  public static int ReleaseMesh(int which) => new Mesh(which == 0 ? "probe-mesh" : "probe-no-mesh").Release() ? 1 : 0;

  private static Mesh parts_mesh;
  private static ulong parts_id;

  private static bool Near(Vec3 a, Vec3 b) => (a - b).Length() < 1e-4f;

  /// a square in two parts, the second with a material, with no component anywhere.
  ///  0 when every step was as it should be, or the number of the first that was not
  public static int MeshInParts()
  {
    var mesh = new Mesh("probe-parts");
    /// the normals are wrong on purpose, and the tangents are whatever they are
    Vec3 wrong = new Vec3(0f, 1f, 0f);
    foreach (Vec3 corner in new[] { new Vec3(0f, 0f, 0f), new Vec3(1f, 0f, 0f), new Vec3(1f, 1f, 0f), new Vec3(0f, 1f, 0f) })
    {
      mesh.AddVertex(corner, wrong, wrong, wrong, new Vec2(corner.X, corner.Y));
    }
    mesh.AddIndices(0, 1, 2);
    if (mesh.SubmeshCount != 1)
    {
      return 1;
    }
    mesh.BeginSubmesh(new Material("probe-part-material"));
    mesh.AddIndices(0, 2, 3);
    if (mesh.SubmeshCount != 2)
    {
      return 2;
    }

    mesh.RecalculateNormals();
    foreach (Vertex vertex in mesh.Vertices)
    {
      if (!Near(vertex.Normal, new Vec3(0f, 0f, 1f)))
      {
        return 3;
      }
    }
    mesh.RecalculateTangents();
    foreach (Vertex vertex in mesh.Vertices)
    {
      if (!Near(vertex.Tangent, new Vec3(1f, 0f, 0f)) || !Near(vertex.Bitangent, new Vec3(0f, 1f, 0f)))
      {
        return 4;
      }
    }
    if (!mesh.GetBounds(out Vec3 min, out Vec3 max) || !Near(min, Vec3.Zero) || !Near(max, new Vec3(1f, 1f, 0f)))
    {
      return 5;
    }

    if (mesh.Path.Length == 0 || !mesh.Path.Contains("probe-parts"))
    {
      return 6;
    }
    if (mesh.Applied || mesh.AssetId != 0)
    {
      return 7;
    }
    if (!mesh.Apply() || !mesh.Applied)
    {
      return 8;
    }
    parts_mesh = mesh;
    parts_id = mesh.AssetId;
    return 0;
  }

  /// the same mesh as one triangle, applied again. 1 when it is the asset it was
  public static int MeshAgain()
  {
    parts_mesh.Clear();
    parts_mesh.AddVertex(0f, 0f, 0f);
    parts_mesh.AddVertex(1f, 0f, 0f);
    parts_mesh.AddVertex(0f, 1f, 0f);
    parts_mesh.AddIndices(0, 1, 2);
    return parts_mesh.SubmeshCount == 1 && parts_mesh.Apply() && parts_mesh.AssetId == parts_id ? 1 : 0;
  }

  private static AudioClip tone;
  private static ulong tone_id;

  private static bool Near(float a, float b) => MathF.Abs(a - b) < 1e-4f;

  /// a quarter second of one channel made from samples, applied, measured and played once,
  ///  and the suite's sound file read. 0 when all of it is as it should be, and otherwise
  ///  the step that is not
  public static int ClipFromSamples()
  {
    tone = new AudioClip("probe-tone", 1, 8000, 2000);
    if (tone.Applied || tone.AssetId != 0 || !Near(tone.Length, 0.25f) || tone.Samples.Length != 2000)
    {
      return 1;
    }
    for (int frame = 0; frame < tone.Frames; frame++)
    {
      tone.SetSample(frame, 0, 0.25f * MathF.Sin(2f * MathF.PI * 440f * frame / tone.SampleRate));
    }
    tone.Samples[3] = 0.75f;
    tone.Gain = 0.5f;
    tone.LoopStart = 500;
    tone.LoopEnd = 1500;
    string path = tone.Path;
    if (!path.EndsWith("probe-tone.audioclip") || !Near(tone.GetSample(3, 0), 0.75f))
    {
      return 2;
    }
    if (!tone.Apply() || !tone.Applied || tone.AssetId == 0 || tone.Path != path)
    {
      return 3;
    }
    tone_id = tone.AssetId;
    /// the engine has it within the call: it is measured and played with nothing run between
    if (!Near(Audio.ClipLength(path), 0.25f))
    {
      return 4;
    }
    if (!Audio.PlayOneShot(tone, new Vec3(0f, 0f, 0f)))
    {
      return 5;
    }

    /// the suite's file has two channels of a quarter second
    AudioClip read = AudioClip.FromFile("probe-read", "heldassets://tone.wav");
    if (read == null || read.Channels != 2 || read.SampleRate != 8000 || read.Frames != 2000 || read.Applied)
    {
      return 6;
    }
    /// a sine: its channels alike, and neither silent
    float loudest = 0f;
    for (int frame = 0; frame < read.Frames; frame++)
    {
      if (!Near(read.GetSample(frame, 0), read.GetSample(frame, 1)))
      {
        return 7;
      }
      loudest = MathF.Max(loudest, MathF.Abs(read.GetSample(frame, 0)));
    }
    if (loudest < 0.2f || loudest > 0.3f)
    {
      return 8;
    }
    if (AudioClip.FromFile("probe-none", "heldassets://nothing.wav") != null)
    {
      return 9;
    }
    return 0;
  }

  /// the same sound twice as long, with no loop and its own loudness, applied again. 1 when
  ///  it is the asset it was
  public static int ClipAgain()
  {
    tone = new AudioClip("probe-tone", 1, 8000, 4000);
    return tone.Apply() && tone.AssetId == tone_id && Near(Audio.ClipLength(tone.Path), 0.5f) ? 1 : 0;
  }

  /// 1 when the engine had it and it is the script's no more
  public static int ClipRelease()
  {
    bool had = tone.Applied;
    tone.Release();
    return had && !tone.Applied ? 1 : 0;
  }

  private static AnimationClip wave;
  private static Vec3 bone_was;

  private static bool Same(Quaternion a, Quaternion b) => MathF.Abs(a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W) > 0.9999f;

  /// the Walker's bones as a script finds them. step 0 is how many it has. step 1 is 0
  ///  when each name, parent and place is as it should be, or the first that is not. step
  ///  2 is 0 when the second bone is where it was, three along x, as its object is
  public static int Bones(int step)
  {
    AnimationComponent animation = Walker.GetComponent<AnimationComponent>();
    if (step == 0)
    {
      return animation.BoneCount;
    }
    if (step == 2)
    {
      return animation.GetBoneWorld(1, out Vec3 now, out _, out _) && Near(now, bone_was + new Vec3(3f, 0f, 0f)) ? 0 : 1;
    }
    string first = animation.BoneName(0);
    string second = animation.BoneName(1);
    if (first == "" || second == "" || first == second || animation.BoneName(2) != "" || animation.BoneName(-1) != "")
    {
      return 1;
    }
    if (animation.FindBone(first) != 0 || animation.FindBone(second) != 1 || animation.FindBone("no such bone") != -1)
    {
      return 2;
    }
    /// a bone hangs from one before it, and the first from none
    if (animation.BoneParent(0) != -1 || animation.BoneParent(1) >= 1 || animation.BoneParent(5) != -1 || animation.BoneParent(-1) != -1)
    {
      return 3;
    }
    if (!animation.GetBoneLocal(1, out Vec3 position, out Quaternion rotation, out Vec3 scale) || animation.GetBoneLocal(2, out _, out _, out _))
    {
      return 4;
    }
    /// a rotation that turns, and a size that is one
    if (!Near(rotation.Length(), 1f) || scale.Length() < 0.1f)
    {
      return 5;
    }
    return animation.GetBoneWorld(1, out bone_was, out _, out _) && !animation.GetBoneWorld(2, out _, out _, out _) ? 0 : 6;
  }

  /// the bone one of the Walker's hangs from
  public static int BoneParentOf(int bone) => Walker.GetComponent<AnimationComponent>().BoneParent(bone);

  /// step 0: the Walker's second bone held at a quarter turn; 0 when it was, and what is
  ///  no bone was not. step 1: 0 when the pose made since has the turn, and the bone is
  ///  let go once and not twice
  public static int HoldBone(int step)
  {
    AnimationComponent animation = Walker.GetComponent<AnimationComponent>();
    Quaternion turn = Quaternion.FromEuler(90f, 0f, 0f);
    if (step == 0)
    {
      if (animation.SetBoneRotation(2, turn) || animation.SetBoneRotation(-1, turn) || animation.ClearBone(1))
      {
        return 1;
      }
      return animation.SetBoneRotation(1, turn) ? 0 : 2;
    }
    if (!animation.GetBoneLocal(1, out _, out Quaternion now, out _) || !Same(now, turn))
    {
      return 1;
    }
    return animation.ClearBone(1) && !animation.ClearBone(1) ? 0 : 2;
  }

  /// a clip of the second bone's quarter turn over a second, made and given to the Walker,
  ///  which applies it. 0 when all of it is as it should be, and otherwise the step that
  ///  is not
  public static int ClipOfKeys()
  {
    AnimationComponent animation = Walker.GetComponent<AnimationComponent>();
    wave = new AnimationClip("probe-wave");
    /// with no key there is nothing to apply
    if (wave.Applied || wave.Apply())
    {
      return 1;
    }
    /// the last key first
    string bone = animation.BoneName(1);
    wave.AddRotationKey(bone, 1f, Quaternion.FromEuler(90f, 0f, 0f));
    wave.AddRotationKey(bone, 0f, Quaternion.Identity);
    if (wave.KeyCount != 2 || !Near(wave.Length, 1f) || !wave.Path.EndsWith("probe-wave.animclip"))
    {
      return 2;
    }
    animation.UseClip(wave);
    if (!wave.Applied || wave.AssetId == 0 || !animation.Clip.EndsWith("probe-wave.animclip"))
    {
      return 3;
    }
    animation.Looping = false;
    animation.Play();
    /// the engine has it within the call
    return Near(animation.Length, 1f) ? 0 : 4;
  }

  /// 0 when the Walker's second bone is turned that many degrees, as its clip has it
  public static int ClipPose(int degrees)
  {
    AnimationComponent animation = Walker.GetComponent<AnimationComponent>();
    return animation.GetBoneLocal(1, out _, out Quaternion now, out _) && Same(now, Quaternion.FromEuler(degrees, 0f, 0f)) ? 0 : 1;
  }

  /// the clip made again with both bones in it, and twice as long. 1 when it is the asset
  ///  it was
  public static int ClipOfKeysAgain()
  {
    AnimationComponent animation = Walker.GetComponent<AnimationComponent>();
    ulong was = wave.AssetId;
    wave.Clear();
    wave.AddRotationKey(animation.BoneName(1), 0f, Quaternion.FromEuler(30f, 0f, 0f));
    wave.AddPositionKey(animation.BoneName(0), 0f, new Vec3(0f, 2f, 0f));
    wave.Duration = 2f;
    return wave.Apply() && wave.AssetId == was && Near(animation.Length, 2f) ? 1 : 0;
  }

  /// 1 when the engine had it, the Walker has it no more and it is the script's no more
  public static int ClipOfKeysRelease()
  {
    Walker.GetComponent<AnimationComponent>().UseClip(null);
    bool had = wave.Applied;
    wave.Release();
    return had && !wave.Applied ? 1 : 0;
  }
}
