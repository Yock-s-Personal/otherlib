using System;
using Other;

/// the maths C# has beside its vectors, for the suite to put beside the engine's own and
///  what Lua and a program were given. what it works from is written again in the suite
public static class MathsApiProbe
{
  private static Mat4 A => Mat4.TRS(new Vec3(3f, -2f, 7f), Quaternion.FromAxisAngle(new Vec3(0f, 1f, 1f).Normalized(), Mathf.Radians(40f)), new Vec3(2f, 0.5f, 3f));
  private static Mat4 B => Mat4.TRS(new Vec3(-1f, 4f, 0.5f), Quaternion.FromAxisAngle(new Vec3(1f, 2f, -1f).Normalized(), Mathf.Radians(120f)), new Vec3(1f, 2f, 1.5f));
  private static Vec3 P => new Vec3(1.5f, -2f, 0.25f);

  private static float Part(Mat4 m, int index) { return m[index / 4, index % 4]; }

  /// one number of something worked out from the two matrices
  public static float Matrix(int what, int index)
  {
    switch (what)
    {
      case 0: return Part(A, index);
      case 1: return Part(A * B, index);
      case 2: return Part(A.Inverse(), index);
      case 3: return Part(A.Transpose(), index);
      case 4: return A.TransformPoint(P)[index];
      case 5: return A.TransformDirection(P)[index];
      case 6: { A.Decompose(out Vec3 place, out _, out _); return place[index]; }
      case 7: { A.Decompose(out _, out Quaternion turn, out _); return index == 0 ? turn.X : index == 1 ? turn.Y : index == 2 ? turn.Z : turn.W; }
      case 8: { A.Decompose(out _, out _, out Vec3 size); return size[index]; }
      case 9: return A.Determinant();
      case 10: return Part(A * A.Inverse(), index);
      case 11: return (A * new Vec4(P.X, P.Y, P.Z, 1f))[index];
      default: return float.NaN;
    }
  }

  /// the number a generator gives after some of the same kind were drawn from that seed.
  ///  kind 0 a float, 1 one from 2 to 6, 2 a whole one from -5 to 20
  public static float Draw(int seed, int drawn, int kind)
  {
    var from = new Other.Random((ulong)seed);
    float last = 0f;
    for (int i = 0; i <= drawn; i++)
    {
      last = kind == 0 ? from.Float() : kind == 1 ? from.Range(2f, 6f) : from.RangeInt(-5, 20);
    }
    return last;
  }

  private static readonly (Vec3 from, Vec3 way, Vec3 on, Vec3 facing, Vec3 least, Vec3 most)[] lines =
  {
    (new Vec3(0f, 5f, 0f), new Vec3(0f, -1f, 0f), new Vec3(0f, 1f, 0f), new Vec3(0f, 1f, 0f), new Vec3(-1f, -1f, -1f), new Vec3(1f, 1f, 1f)),
    (new Vec3(0f, 5f, 0f), new Vec3(0f, 1f, 0f), new Vec3(0f, 1f, 0f), new Vec3(0f, 1f, 0f), new Vec3(-1f, -1f, -1f), new Vec3(1f, 1f, 1f)),
    (new Vec3(0.5f, 0.5f, 0.5f), new Vec3(1f, 0f, 0f), new Vec3(0f, 1f, 0f), new Vec3(0f, 1f, 0f), new Vec3(-1f, -1f, -1f), new Vec3(1f, 1f, 1f)),
    (new Vec3(-4f, 2f, -3f), new Vec3(4f, -1.5f, 3f), new Vec3(0f, 0.5f, 0f), new Vec3(1f, 2f, 0f), new Vec3(-1f, -1f, -1f), new Vec3(1f, 1f, 1f)),
    (new Vec3(5f, 0.5f, 0f), new Vec3(-1f, 0f, 0f), new Vec3(2f, 0f, 0f), new Vec3(1f, 0f, 0f), new Vec3(-1f, -1f, -1f), new Vec3(1f, 1f, 1f)),
    (new Vec3(5f, 3f, 0f), new Vec3(-1f, 0f, 0f), new Vec3(2f, 0f, 0f), new Vec3(-1f, 0f, 0f), new Vec3(-1f, -1f, -1f), new Vec3(1f, 1f, 1f)),
  };

  /// how far along one of the lines it meets its plane (0) or its box (1), and -1 when
  ///  it does not
  public static float RayHit(int which, int against)
  {
    var line = lines[which];
    var along = new Ray(line.from, line.way.Normalized());
    float distance;
    bool met = against == 0 ? along.HitPlane(new Plane(line.on, line.facing), out distance) : along.HitBounds(new Bounds(line.least, line.most), out distance);
    return met ? distance : -1f;
  }

  private static readonly Func<float>[] numbers =
  {
    () => Mathf.Sin(0.7f), () => Mathf.Cos(0.7f), () => Mathf.Tan(0.7f), () => Mathf.Asin(0.4f), () => Mathf.Acos(0.4f), () => Mathf.Atan(1.7f),
    () => Mathf.Atan2(1.2f, 0.7f), () => Mathf.Radians(75f), () => Mathf.Degrees(1.2f), () => Mathf.Sqrt(7f), () => Mathf.Pow(2.5f, 3f), () => Mathf.Abs(-3.25f),
    () => Mathf.Sign(-2f), () => Mathf.Min(2f, -3f), () => Mathf.Max(2f, -3f), () => Mathf.Clamp(5f, -1f, 2f), () => Mathf.Floor(-2.5f), () => Mathf.Ceil(-2.5f),
    () => Mathf.Round(2.5f), () => Mathf.Lerp(2f, 6f, 0.25f), () => Mathf.Lerp(2f, 6f, 1.5f),
  };

  public static int Numbers() { return numbers.Length; }
  public static float Number(int row) { return numbers[row](); }

  /// one part of a colour. 0 red, 1 from a hue, 2 a blend, 3 from bytes, 4 from a Vec3
  public static float Colour(int what, int part)
  {
    Vec4 made = what switch
    {
      0 => Color.Red,
      1 => Color.FromHSV(0.6f, 0.8f, 0.9f),
      2 => Color.Lerp(Color.Red, Color.Blue, 0.25f),
      3 => Color.FromBytes(255, 128, 0, 64),
      _ => (Color)new Vec3(0.1f, 0.2f, 0.3f),
    };
    return made[part];
  }

  /// one part of something asked of a plane and a box
  public static float Shape(int what, int part)
  {
    var plane = new Plane(new Vec3(0f, 2f, 0f), new Vec3(0f, 2f, 0f));
    var box = new Bounds(new Vec3(-1f, -2f, -3f), new Vec3(4f, 5f, 6f));
    Vec3 point = new Vec3(3f, 5f, -1f);
    Vec3 outside = new Vec3(5f, 0f, 0f);
    switch (what)
    {
      case 0: return plane.DistanceTo(point);
      case 1: return plane.ClosestPoint(point)[part];
      case 2: return (box.Contains(point) ? 1f : 0f) + (box.Contains(outside) ? 2f : 0f);
      case 3: return box.Center[part];
      case 4: return box.Size[part];
      case 5: return box.Encapsulate(outside).Max[part];
      case 6: return (box.Intersects(new Bounds(new Vec3(3f, 3f, 3f), new Vec3(9f, 9f, 9f))) ? 1f : 0f) + (box.Intersects(new Bounds(new Vec3(5f, 6f, 7f), new Vec3(9f, 9f, 9f))) ? 2f : 0f);
      default: return float.NaN;
    }
  }
}
