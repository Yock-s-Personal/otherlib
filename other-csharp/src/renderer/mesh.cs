using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
using OtherCsBindings;

namespace Other
{
  public class Mesh
  {
    [NativeFunction("MeshRelease")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeRelease;
    [NativeFunction("MeshPath")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*> NativePath;
    [NativeFunction("MeshApply")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float*, int, int*, int, int*, byte*, int, ulong> NativeApply;

    private List<Vertex> vertices;
    private List<Index> indices;
    /// the first triangle of each submesh, rising, and the path of its material
    private readonly List<int> part_firsts = new List<int>();
    private readonly List<string> part_materials = new List<string>();
    private ulong asset_id;

    public string Name { get; set; }
    public List<Vertex> Vertices
    {
      get { return vertices; }
      set { vertices = value; }
    }
    public List<Index> Indices
    {
      get { return indices; }
      set { indices = value; }
    }
    public int VertexCount
    {
      get { return Vertices.Count; }
    }
    public int IndexCount
    {
      get { return indices.Count; }
    }

    /// what names the mesh where a model is named by its path. it is the same before the
    ///  mesh is applied as after
    public string Path
    {
      get
      {
        unsafe
        {
          using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
          return Utf8Arg.Read(NativePath(name_utf8.Pointer));
        }
      }
    }

    /// the asset the engine holds it as, which is what RenderComponent.ModelAssetId takes.
    ///  0 until it is applied, and after Release
    public ulong AssetId => asset_id;
    public bool Applied => asset_id != 0;

    /// how many submeshes it is drawn as: one, until BeginSubmesh has made it more
    public int SubmeshCount => Math.Max(part_firsts.Count, 1);

    public Mesh(string name)
    {
      Name = name;

      vertices = new List<Vertex>();
      indices = new List<Index>();
    }

    /// the engine makes the mesh of what has been added, with no component needed: an
    ///  object is drawn with it once its RenderComponent is given it (Model, UseModel or
    ///  ModelAssetId). applied again after a change, every object drawn with it is drawn
    ///  with the new one from the next frame, and is never without one. false when it has
    ///  no triangles, or nothing is drawn here
    public bool Apply()
    {
      List<RawVertex> raw_vertices = new List<RawVertex>();
      List<float> vertex_data = new List<float>();
      vertices.ForEach(vertex => raw_vertices.Add(vertex.ToRawVertex()));
      raw_vertices.ForEach(raw_vertex => raw_vertex.AddToList(vertex_data));

      List<RawIndex> raw_indices = new List<RawIndex>();
      List<int> index_data = new List<int>();
      indices.ForEach(index => raw_indices.Add(index.ToRawIndex()));
      raw_indices.ForEach(raw_index => raw_index.AddToList(index_data));

      Span<float> vertex_span = CollectionsMarshal.AsSpan(vertex_data);
      Span<int> index_span = CollectionsMarshal.AsSpan(index_data);
      int[] firsts = part_firsts.ToArray();
      string materials = string.Join('\n', part_materials);
      unsafe
      {
        fixed (float* vertex_ptr = vertex_span)
        fixed (int* index_ptr = index_span)
        fixed (int* firsts_ptr = firsts)
        {
          using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
          using var materials_utf8 = new Utf8Arg(materials, stackalloc byte[Utf8Arg.StackSize]);
          asset_id = NativeApply(name_utf8.Pointer, vertex_ptr, VertexCount, index_ptr, IndexCount, firsts_ptr, materials_utf8.Pointer, firsts.Length);
        }
      }
      return asset_id != 0;
    }

    /// what the engine made of the mesh is unloaded: an object that still has it is drawn
    ///  with nothing. what was added here is kept, and applying the mesh makes it again.
    ///  false when the engine has nothing under the mesh's name
    public bool Release()
    {
      asset_id = 0;
      unsafe
      {
        using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeRelease(name_utf8.Pointer);
      }
    }

    /// every vertex, triangle and submesh is taken away. the engine's mesh is as it was
    ///  until Apply
    public void Clear()
    {
      vertices.Clear();
      indices.Clear();
      part_firsts.Clear();
      part_materials.Clear();
    }

    /// the triangles added from here on are a submesh of their own, drawn with the
    ///  material at the path: a material file's, or a Material's Path. "" for the
    ///  pipeline's own values. what was added before the first is a submesh with no
    ///  material. a RenderComponent's own Material is drawn in place of them all
    public void BeginSubmesh(string material = "")
    {
      if (part_firsts.Count == 0 && indices.Count > 0)
      {
        part_firsts.Add(0);
        part_materials.Add("");
      }
      /// one begun with no triangle in it yet is begun again
      if (part_firsts.Count > 0 && part_firsts[part_firsts.Count - 1] == indices.Count)
      {
        part_materials[part_materials.Count - 1] = material ?? "";
        return;
      }
      part_firsts.Add(indices.Count);
      part_materials.Add(material ?? "");
    }
    public void BeginSubmesh(Material material)
    {
      BeginSubmesh(material != null ? material.Path : "");
    }

    public void AddVertex(float x, float y, float z)
    {
      AddVertex(new Vec3(x, y, z));
    }
    public void AddVertex(Vec3 position)
    {
      vertices.Add(new Vertex(position));
    }
    public void AddVertex(Vec3 position, Vec3 normal)
    {
      vertices.Add(new Vertex(position, normal));
    }
    public void AddVertex(Vec3 position, Vec3 normal, Vec3 tangent, Vec3 bitangent)
    {
      vertices.Add(new Vertex(position, normal, tangent, bitangent));
    }
    public void AddVertex(Vec3 position, Vec3 normal, Vec3 tangent, Vec3 bitangent, Vec2 tex_coords)
    {
      vertices.Add(new Vertex(position, normal, tangent, bitangent, tex_coords));
    }
    public void AddVertex(Vec3 position, Vec3 normal, Vec3 tangent, Vec3 bitangent, Vec2 tex_coords, IntVec4 bone_ids, Vec4 bone_weights)
    {
      vertices.Add(new Vertex(position, normal, tangent, bitangent, tex_coords, bone_ids, bone_weights));
    }

    public void AddIndices(int i1, int i2, int i3)
    {
      indices.Add(new Index(i1, i2, i3));
    }
    public void AddIndex(Index index)
    {
      indices.Add(index);
    }

    /// each vertex's normal from the triangles that share it, a larger triangle counting
    ///  for more. a vertex in no triangle keeps the normal it has. vertices that are to
    ///  have a hard edge between them are added twice
    public void RecalculateNormals()
    {
      Vec3[] sums = new Vec3[vertices.Count];
      foreach (Index triangle in indices)
      {
        if (!Has(triangle))
        {
          continue;
        }
        Vec3 a = vertices[triangle.VertexIndex1].Position;
        Vec3 b = vertices[triangle.VertexIndex2].Position;
        Vec3 c = vertices[triangle.VertexIndex3].Position;
        /// its length is twice the triangle's area, which is the weight
        Vec3 face = Vec3.Cross(b - a, c - a);
        sums[triangle.VertexIndex1] += face;
        sums[triangle.VertexIndex2] += face;
        sums[triangle.VertexIndex3] += face;
      }
      for (int i = 0; i < vertices.Count; i++)
      {
        if (sums[i].LengthSquared() <= kSmallest)
        {
          continue;
        }
        Vertex vertex = vertices[i];
        vertex.Normal = sums[i].Normalized();
        vertices[i] = vertex;
      }
    }

    /// each vertex's tangent and bitangent from its normal and the way its triangles'
    ///  texture coordinates run, which a normal map needs. after RecalculateNormals, where
    ///  both are wanted. a vertex whose triangles have no spread of texture coordinates
    ///  is given a pair square to its normal
    public void RecalculateTangents()
    {
      Vec3[] along_u = new Vec3[vertices.Count];
      Vec3[] along_v = new Vec3[vertices.Count];
      foreach (Index triangle in indices)
      {
        if (!Has(triangle))
        {
          continue;
        }
        Vertex a = vertices[triangle.VertexIndex1];
        Vertex b = vertices[triangle.VertexIndex2];
        Vertex c = vertices[triangle.VertexIndex3];
        Vec3 edge_1 = b.Position - a.Position;
        Vec3 edge_2 = c.Position - a.Position;
        float u_1 = b.TexCoord.X - a.TexCoord.X;
        float v_1 = b.TexCoord.Y - a.TexCoord.Y;
        float u_2 = c.TexCoord.X - a.TexCoord.X;
        float v_2 = c.TexCoord.Y - a.TexCoord.Y;
        float spread = u_1 * v_2 - u_2 * v_1;
        if (MathF.Abs(spread) <= kSmallest)
        {
          continue;
        }
        Vec3 u = (edge_1 * v_2 - edge_2 * v_1) / spread;
        Vec3 v = (edge_2 * u_1 - edge_1 * u_2) / spread;
        along_u[triangle.VertexIndex1] += u;
        along_u[triangle.VertexIndex2] += u;
        along_u[triangle.VertexIndex3] += u;
        along_v[triangle.VertexIndex1] += v;
        along_v[triangle.VertexIndex2] += v;
        along_v[triangle.VertexIndex3] += v;
      }
      for (int i = 0; i < vertices.Count; i++)
      {
        Vertex vertex = vertices[i];
        Vec3 normal = vertex.Normal;
        /// what of the sum lies in the surface
        Vec3 tangent = along_u[i] - normal * Vec3.Dot(normal, along_u[i]);
        if (tangent.LengthSquared() <= kSmallest)
        {
          Vec3 other = MathF.Abs(normal.X) < 0.9f ? Vec3.UnitX : Vec3.UnitY;
          tangent = other - normal * Vec3.Dot(normal, other);
        }
        tangent = tangent.Normalized();
        Vec3 bitangent = Vec3.Cross(normal, tangent);
        /// texture coordinates that are mirrored run the other way
        if (Vec3.Dot(bitangent, along_v[i]) < 0f)
        {
          bitangent = -bitangent;
        }
        vertex.Tangent = tangent;
        vertex.Bitangent = bitangent;
        vertices[i] = vertex;
      }
    }

    /// the box round every vertex. false, and both at zero, when there is no vertex
    public bool GetBounds(out Vec3 min, out Vec3 max)
    {
      min = Vec3.Zero;
      max = Vec3.Zero;
      if (vertices.Count == 0)
      {
        return false;
      }
      min = vertices[0].Position;
      max = vertices[0].Position;
      foreach (Vertex vertex in vertices)
      {
        min = Vec3.Min(min, vertex.Position);
        max = Vec3.Max(max, vertex.Position);
      }
      return true;
    }

    /// writes the points and triangles kept here as a model file (.glb), at a path
    ///  Assets.WriteBytes writes by: each submesh a part of the model, its texture
    ///  coordinates as they are here. bones and the submeshes' materials are not written.
    ///  empty when it was written; otherwise why it was not
    public string Save(string path)
    {
      if (indices.Count == 0)
      {
        return "The mesh has no triangles.";
      }
      foreach (Index triangle in indices)
      {
        if (!Has(triangle))
        {
          return "A triangle of the mesh names a point the mesh has not.";
        }
      }
      return Assets.WriteBytes(path, FileEncoders.Glb(Name, vertices, indices, part_firsts));
    }

    private const float kSmallest = 1e-12f;

    private bool Has(Index triangle)
    {
      return InRange(triangle.VertexIndex1) && InRange(triangle.VertexIndex2) && InRange(triangle.VertexIndex3);
    }

    private bool InRange(int vertex)
    {
      return vertex >= 0 && vertex < vertices.Count;
    }
  }
}
