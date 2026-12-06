using System;
using System.IO;
using Other;

/// a script's own texture, mesh, sound, clip and material written as files, as C# has it,
///  for the suite to read back. the suite has mounted a folder as "heldassets", and every
///  file goes under its folder "written", which is not there before
public static class AssetWriteProbe
{
  private const string kFolder = "heldassets://written/";

  private static bool Near(float a, float b) => MathF.Abs(a - b) < 1e-6f;

  /// four by two: its first row red, its second blue, and the last pixel half solid. 1
  ///  when it was written and read back is the same pixels
  public static int SaveTexture()
  {
    var made = new Texture("probe-written", 4, 2);
    for (int x = 0; x < 4; x++)
    {
      made.SetPixel(x, 0, Color.Red);
      made.SetPixel(x, 1, Color.Blue);
    }
    made.Bytes[4 * 7 + 3] = 128;
    if (made.Save(kFolder + "made.png") != "")
    {
      return 0;
    }
    Texture? read = Texture.FromFile("probe-written-read", kFolder + "made.png");
    return read != null && read.Width == 4 && read.Height == 2 && read.Bytes.SequenceEqual(made.Bytes) ? 1 : 0;
  }

  /// a square of two triangles, each a submesh of its own, with the texture's first row
  ///  along its top
  public static int SaveMesh()
  {
    var made = new Mesh("probe-written");
    Vec3 out_of = new Vec3(0f, 0f, 1f);
    Vec3 right = new Vec3(1f, 0f, 0f);
    Vec3 up = new Vec3(0f, 1f, 0f);
    made.AddVertex(new Vec3(0f, 0f, 0f), out_of, right, up, new Vec2(0f, 1f));
    made.AddVertex(new Vec3(2f, 0f, 0f), out_of, right, up, new Vec2(1f, 1f));
    made.AddVertex(new Vec3(2f, 3f, 0f), out_of, right, up, new Vec2(1f, 0f));
    made.AddVertex(new Vec3(0f, 3f, 0f), out_of, right, up, new Vec2(0f, 0f));
    made.BeginSubmesh();
    made.AddIndices(0, 1, 2);
    made.BeginSubmesh();
    made.AddIndices(0, 2, 3);
    return made.Save(kFolder + "made.glb") == "" ? 1 : 0;
  }

  /// two channels of four frames, each sample its own number. 1 when it was written and
  ///  read back is the same samples
  public static int SaveSound()
  {
    var made = new AudioClip("probe-written", 2, 8000, 4);
    for (int frame = 0; frame < 4; frame++)
    {
      made.SetSample(frame, 0, 0.1f * (frame + 1));
      made.SetSample(frame, 1, -0.2f * (frame + 1));
    }
    if (made.Save(kFolder + "made.wav") != "")
    {
      return 0;
    }
    AudioClip? read = AudioClip.FromFile("probe-written-read", kFolder + "made.wav");
    if (read == null || read.Channels != 2 || read.SampleRate != 8000 || read.Frames != 4)
    {
      return 0;
    }
    for (int frame = 0; frame < 4; frame++)
    {
      if (!Near(read.GetSample(frame, 0), 0.1f * (frame + 1)) || !Near(read.GetSample(frame, 1), -0.2f * (frame + 1)))
      {
        return 0;
      }
    }
    return 1;
  }

  /// an arm that goes up over two seconds. 1 when it was written and the engine has no
  ///  clip of it
  public static int SaveClip()
  {
    var made = new AnimationClip("probe-written");
    made.AddPositionKey("arm", 0f, new Vec3(0f, 0f, 0f));
    made.AddPositionKey("arm", 2f, new Vec3(0f, 4f, 0f));
    return made.Save(kFolder + "made.oanim") == "" && !made.Applied ? 1 : 0;
  }

  /// its slot is given the texture's file by its mount, and it is written into a folder
  ///  beside the texture's
  public static int SaveMaterial()
  {
    var made = new Material("probe-written");
    return made.Set("roughness", 0.25f) && made.SetTexture("albedo", kFolder + "made.png") && made.Save(kFolder + "materials/made.oass") == "" ? 1 : 0;
  }

  /// by where it is on the disk, into folders that are not there, and over itself
  public static int WriteText()
  {
    string file = Path.Combine(Path.GetTempPath(), "other-asset-hold-tests", "whole", "deep", "made.txt");
    return Assets.WriteText(file, "written once, and longer") == "" && Assets.WriteText(file, "written") == "" && File.ReadAllText(file) == "written" &&
           Assets.ReadText(kFolder + "../whole/deep/made.txt") == "written" ? 1 : 0;
  }

  /// each is refused with why: a mount there is none of, no path, a folder, a mesh with
  ///  no triangle, a clip with no key
  public static int Refused()
  {
    byte[] bytes = new byte[] { 1, 2, 3 };
    return Assets.WriteBytes("nomount://made.bin", bytes) != "" && Assets.WriteBytes("", bytes) != "" && Assets.WriteBytes("heldassets://written", bytes) != "" &&
           new Mesh("probe-empty").Save(kFolder + "empty.glb") != "" && new AnimationClip("probe-empty").Save(kFolder + "empty.oanim") != "" ? 1 : 0;
  }
}
