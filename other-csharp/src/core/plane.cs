using System;
using System.Runtime.InteropServices;

namespace Other
{
  /// a flat surface with no edge: the way it faces, of length one, and how far along
  ///  that way it is from the middle of the world
  [StructLayout(LayoutKind.Sequential)]
  public struct Plane
  {
    public Vec3 Normal;
    public float Distance;

    /// the plane through a point that faces a way
    public Plane(Vec3 point, Vec3 normal)
    {
      Normal = normal.Normalized();
      Distance = Vec3.Dot(Normal, point);
    }

    /// how far a point is from it: more than 0 on the side it faces, less behind it
    public float DistanceTo(Vec3 point) => Vec3.Dot(Normal, point) - Distance;

    /// the place on it nearest a point
    public Vec3 ClosestPoint(Vec3 point) => point - Normal * DistanceTo(point);

    public override string ToString() => $"Plane({Normal}, {Distance})";
  }
}
