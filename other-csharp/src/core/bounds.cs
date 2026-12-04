using System;
using System.Runtime.InteropServices;

namespace Other
{
  /// a box with its sides along the world's: its least corner and its most
  [StructLayout(LayoutKind.Sequential)]
  public struct Bounds
  {
    public Vec3 Min;
    public Vec3 Max;

    public Bounds(Vec3 min, Vec3 max)
    {
      Min = min;
      Max = max;
    }

    public static Bounds FromCenterSize(Vec3 center, Vec3 size) => new Bounds(center - size * 0.5f, center + size * 0.5f);

    public Vec3 Center => (Min + Max) * 0.5f;
    public Vec3 Size => Max - Min;

    /// on a side counts as inside
    public bool Contains(Vec3 point)
    {
      return point.X >= Min.X && point.X <= Max.X && point.Y >= Min.Y && point.Y <= Max.Y && point.Z >= Min.Z && point.Z <= Max.Z;
    }

    public bool Intersects(Bounds other)
    {
      return Min.X <= other.Max.X && Max.X >= other.Min.X && Min.Y <= other.Max.Y && Max.Y >= other.Min.Y && Min.Z <= other.Max.Z && Max.Z >= other.Min.Z;
    }

    /// the box grown, if it has to, until the point is in it
    public Bounds Encapsulate(Vec3 point)
    {
      return new Bounds(
        new Vec3(MathF.Min(Min.X, point.X), MathF.Min(Min.Y, point.Y), MathF.Min(Min.Z, point.Z)),
        new Vec3(MathF.Max(Max.X, point.X), MathF.Max(Max.Y, point.Y), MathF.Max(Max.Z, point.Z)));
    }

    public override string ToString() => $"Bounds({Min}, {Max})";
  }
}
