using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using OtherCsBindings;

namespace Other
{
#nullable enable
  public struct RaycastHit
  {
    public UInt64 ObjectId;
    public Vec3 Point;
    public Vec3 Normal;
    public float Distance;

    /// the object that was hit; null when nothing was
    public SceneObject? Object => SceneObject.FromId(ObjectId);
  }

  /// the physics of the scene scripts are in: what a line or a shape meets, what a shape
  ///  is in, and gravity. a query looks at the layers of its mask, and at triggers only
  ///  when it is told to
  public static class Physics
  {
    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeHit
    {
      public UInt64 Object;
      public float Px, Py, Pz;
      public float Nx, Ny, Nz;
      public float Distance;
      public UInt32 Found;
    }

    [NativeFunction("PhysicsRaycast")]
    internal static unsafe delegate* unmanaged[Cdecl]<float, float, float, float, float, float, float, UInt64*, float*, float*, float*, UInt32> NativePhysicsRaycast;
    [NativeFunction("PhysicsCast")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, float*, float*, UInt32, UInt32, NativeHit*, UInt32> NativeCast;
    [NativeFunction("PhysicsCastAll")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, float*, float*, UInt32, UInt32, NativeHit*, int, int> NativeCastAll;
    [NativeFunction("PhysicsOverlap")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, float*, float*, UInt32, UInt32, UInt64*, int, int> NativeOverlap;
    [NativeFunction("PhysicsMask")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, UInt32> NativeMask;
    [NativeFunction("PhysicsLayerNames")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*> NativeLayerNames;
    [NativeFunction("PhysicsGetGravity")]
    internal static unsafe delegate* unmanaged[Cdecl]<float*, void> NativeGetGravity;
    [NativeFunction("PhysicsSetGravity")]
    internal static unsafe delegate* unmanaged[Cdecl]<float, float, float, void> NativeSetGravity;

    /// every layer the project names, and any it comes to name
    public const uint AllLayers = 0xFFFFFFFF;

    private const int kPoint = 0;
    private const int kSphere = 1;
    private const int kBox = 2;
    private const int kCapsule = 3;
    /// how many are read at once before more room is made
    private const int kRoom = 32;

    /// the layers named, as a query's mask and a body's Layers: Physics.Mask("enemies",
    ///  "walls"). a name the project has not is said in the log and left out
    public static uint Mask(params string[] names)
    {
      unsafe
      {
        using var names_utf8 = new Utf8Arg(string.Join(",", names), stackalloc byte[Utf8Arg.StackSize]);
        return NativeMask(names_utf8.Pointer);
      }
    }

    /// the project's layers by name, in the order their bits are in
    public static string[] LayerNames
    {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeLayerNames()).Split('\n', StringSplitOptions.RemoveEmptyEntries);
        }
      }
    }

    public static Vec3 Gravity
    {
      get
      {
        unsafe
        {
          float* g = stackalloc float[3];
          NativeGetGravity(g);
          return new Vec3(g[0], g[1], g[2]);
        }
      }
      set
      {
        unsafe
        {
          NativeSetGravity(value.X, value.Y, value.Z);
        }
      }
    }

    /// closest hit against the active scene's physics world; sensors are triggers, not
    /// surfaces, and never hit. false = nothing within max_distance
    public static bool Raycast(Vec3 origin, Vec3 direction, float max_distance, out RaycastHit hit)
    {
      return Raycast(origin, direction, max_distance, out hit, AllLayers);
    }

    public static bool Raycast(Vec3 origin, Vec3 direction, float max_distance, out RaycastHit hit, uint mask, bool triggers = false)
    {
      return Cast(kPoint, origin, direction, max_distance, 0f, 0f, Vec3.Zero, Quaternion.Identity, mask, triggers, out hit);
    }

    /// every body the line passes through, nearest first, each once
    public static RaycastHit[] RaycastAll(Vec3 origin, Vec3 direction, float max_distance, uint mask = AllLayers, bool triggers = false)
    {
      return CastAll(kPoint, origin, direction, max_distance, 0f, 0f, Vec3.Zero, Quaternion.Identity, mask, triggers);
    }

    /// a sphere moved along a line: the first thing it touches. the hit's distance is how
    ///  far the sphere's middle had gone
    public static bool SphereCast(Vec3 origin, float radius, Vec3 direction, float max_distance, out RaycastHit hit, uint mask = AllLayers, bool triggers = false)
    {
      return Cast(kSphere, origin, direction, max_distance, radius, 0f, Vec3.Zero, Quaternion.Identity, mask, triggers, out hit);
    }

    public static RaycastHit[] SphereCastAll(Vec3 origin, float radius, Vec3 direction, float max_distance, uint mask = AllLayers, bool triggers = false)
    {
      return CastAll(kSphere, origin, direction, max_distance, radius, 0f, Vec3.Zero, Quaternion.Identity, mask, triggers);
    }

    public static bool BoxCast(Vec3 origin, Vec3 half_extents, Quaternion rotation, Vec3 direction, float max_distance, out RaycastHit hit, uint mask = AllLayers,
                               bool triggers = false)
    {
      return Cast(kBox, origin, direction, max_distance, 0f, 0f, half_extents, rotation, mask, triggers, out hit);
    }

    public static RaycastHit[] BoxCastAll(Vec3 origin, Vec3 half_extents, Quaternion rotation, Vec3 direction, float max_distance, uint mask = AllLayers,
                                          bool triggers = false)
    {
      return CastAll(kBox, origin, direction, max_distance, 0f, 0f, half_extents, rotation, mask, triggers);
    }

    /// a capsule's straight part lies along its own Y, half_height each way from its middle
    public static bool CapsuleCast(Vec3 origin, float radius, float half_height, Quaternion rotation, Vec3 direction, float max_distance, out RaycastHit hit,
                                   uint mask = AllLayers, bool triggers = false)
    {
      return Cast(kCapsule, origin, direction, max_distance, radius, half_height, Vec3.Zero, rotation, mask, triggers, out hit);
    }

    public static RaycastHit[] CapsuleCastAll(Vec3 origin, float radius, float half_height, Quaternion rotation, Vec3 direction, float max_distance,
                                              uint mask = AllLayers, bool triggers = false)
    {
      return CastAll(kCapsule, origin, direction, max_distance, radius, half_height, Vec3.Zero, rotation, mask, triggers);
    }

    /// the objects whose bodies a shape at a place is in
    public static IReadOnlyList<SceneObject> OverlapSphere(Vec3 center, float radius, uint mask = AllLayers, bool triggers = false)
    {
      return Overlap(kSphere, center, radius, 0f, Vec3.Zero, Quaternion.Identity, mask, triggers);
    }

    public static IReadOnlyList<SceneObject> OverlapBox(Vec3 center, Vec3 half_extents, Quaternion rotation, uint mask = AllLayers, bool triggers = false)
    {
      return Overlap(kBox, center, 0f, 0f, half_extents, rotation, mask, triggers);
    }

    public static IReadOnlyList<SceneObject> OverlapCapsule(Vec3 center, float radius, float half_height, Quaternion rotation, uint mask = AllLayers,
                                                           bool triggers = false)
    {
      return Overlap(kCapsule, center, radius, half_height, Vec3.Zero, rotation, mask, triggers);
    }

    public static IReadOnlyList<SceneObject> OverlapPoint(Vec3 point, uint mask = AllLayers, bool triggers = false)
    {
      return Overlap(kPoint, point, 0f, 0f, Vec3.Zero, Quaternion.Identity, mask, triggers);
    }

    private static unsafe void Shape(float* of, float radius, float half_height, Vec3 half_extents, Quaternion rotation)
    {
      of[0] = radius;
      of[1] = half_height;
      of[2] = half_extents.X;
      of[3] = half_extents.Y;
      of[4] = half_extents.Z;
      of[5] = rotation.X;
      of[6] = rotation.Y;
      of[7] = rotation.Z;
      of[8] = rotation.W;
    }

    private static unsafe void Line(float* line, Vec3 origin, Vec3 direction, float max_distance)
    {
      line[0] = origin.X;
      line[1] = origin.Y;
      line[2] = origin.Z;
      line[3] = direction.X;
      line[4] = direction.Y;
      line[5] = direction.Z;
      line[6] = max_distance;
    }

    private static RaycastHit Read(in NativeHit hit)
    {
      return new RaycastHit {
        ObjectId = hit.Object,
        Point = new Vec3(hit.Px, hit.Py, hit.Pz),
        Normal = new Vec3(hit.Nx, hit.Ny, hit.Nz),
        Distance = hit.Distance,
      };
    }

    private static bool Cast(int kind, Vec3 origin, Vec3 direction, float max_distance, float radius, float half_height, Vec3 half_extents, Quaternion rotation,
                             uint mask, bool triggers, out RaycastHit hit)
    {
      unsafe
      {
        float* line = stackalloc float[7];
        float* of = stackalloc float[9];
        Line(line, origin, direction, max_distance);
        Shape(of, radius, half_height, half_extents, rotation);
        NativeHit found = default;
        bool any = NativeCast(kind, line, of, mask, triggers ? 1u : 0u, &found) != 0;
        hit = Read(found);
        return any;
      }
    }

    private static RaycastHit[] CastAll(int kind, Vec3 origin, Vec3 direction, float max_distance, float radius, float half_height, Vec3 half_extents,
                                        Quaternion rotation, uint mask, bool triggers)
    {
      unsafe
      {
        float* line = stackalloc float[7];
        float* of = stackalloc float[9];
        Line(line, origin, direction, max_distance);
        Shape(of, radius, half_height, half_extents, rotation);

        NativeHit* some = stackalloc NativeHit[kRoom];
        int count = NativeCastAll(kind, line, of, mask, triggers ? 1u : 0u, some, kRoom);
        if (count <= kRoom)
        {
          RaycastHit[] hits = new RaycastHit[Math.Max(count, 0)];
          for (int i = 0; i < hits.Length; i++)
          {
            hits[i] = Read(some[i]);
          }
          return hits;
        }

        /// more than there was room for: asked again with room for them all
        NativeHit[] all = new NativeHit[count];
        fixed (NativeHit* room = all)
        {
          count = Math.Min(NativeCastAll(kind, line, of, mask, triggers ? 1u : 0u, room, all.Length), all.Length);
        }
        RaycastHit[] every = new RaycastHit[count];
        for (int i = 0; i < count; i++)
        {
          every[i] = Read(all[i]);
        }
        return every;
      }
    }

    private static IReadOnlyList<SceneObject> Overlap(int kind, Vec3 center, float radius, float half_height, Vec3 half_extents, Quaternion rotation, uint mask,
                                                      bool triggers)
    {
      unsafe
      {
        float* at = stackalloc float[3];
        at[0] = center.X;
        at[1] = center.Y;
        at[2] = center.Z;
        float* of = stackalloc float[9];
        Shape(of, radius, half_height, half_extents, rotation);

        UInt64* some = stackalloc UInt64[kRoom];
        int count = NativeOverlap(kind, at, of, mask, triggers ? 1u : 0u, some, kRoom);
        if (count <= kRoom)
        {
          return SceneObject.FromIds(some, Math.Max(count, 0));
        }

        UInt64[] all = new UInt64[count];
        fixed (UInt64* room = all)
        {
          count = Math.Min(NativeOverlap(kind, at, of, mask, triggers ? 1u : 0u, room, all.Length), all.Length);
          return SceneObject.FromIds(room, count);
        }
      }
    }
  }
#nullable disable
}
