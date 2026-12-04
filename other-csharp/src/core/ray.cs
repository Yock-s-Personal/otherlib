using System;
using System.Runtime.InteropServices;

namespace Other
{
  /// a line from a place, one way. its direction is of length one when the engine made it
  [StructLayout(LayoutKind.Sequential)]
  public struct Ray
  {
    public Vec3 Origin;
    public Vec3 Direction;

    public Ray(Vec3 origin, Vec3 direction)
    {
      Origin = origin;
      Direction = direction;
    }

    /// the place that far along it
    public Vec3 GetPoint(float distance) => Origin + Direction * distance;

    /// how far along it meets a plane. false when it never does ahead of where it begins
    public bool HitPlane(Plane plane, out float distance)
    {
      distance = 0f;
      float facing = Vec3.Dot(plane.Normal, Direction);
      if (MathF.Abs(facing) < 1e-6f)
      {
        return false;
      }
      float along = (plane.Distance - Vec3.Dot(plane.Normal, Origin)) / facing;
      if (along < 0f)
      {
        return false;
      }
      distance = along;
      return true;
    }

    /// how far along it goes into a box: 0 when it begins inside. false when it never does
    public bool HitBounds(Bounds bounds, out float distance)
    {
      distance = 0f;
      float nearest = 0f;
      float farthest = float.MaxValue;
      for (int axis = 0; axis < 3; axis++)
      {
        float from = Origin[axis];
        float way = Direction[axis];
        /// along a side: it meets the box only from between that side and the one across
        if (MathF.Abs(way) < 1e-8f)
        {
          if (from < bounds.Min[axis] || from > bounds.Max[axis])
          {
            return false;
          }
          continue;
        }
        float enters = (bounds.Min[axis] - from) / way;
        float leaves = (bounds.Max[axis] - from) / way;
        if (enters > leaves)
        {
          (enters, leaves) = (leaves, enters);
        }
        nearest = MathF.Max(nearest, enters);
        farthest = MathF.Min(farthest, leaves);
        if (nearest > farthest)
        {
          return false;
        }
      }
      distance = nearest;
      return true;
    }

    public override string ToString() => $"Ray({Origin}, {Direction})";
  }
}
