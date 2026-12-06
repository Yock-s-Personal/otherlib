using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

namespace Other
{
  /// the files a script's own texture, mesh and sound are written as: what the engine's
  ///  importers read back as the same pixels, points and samples
  internal static class FileEncoders
  {
    private const uint kCrcPolynomial = 0xEDB88320u;
    private static readonly uint[] crc_table = MakeCrcTable();

    /// a PNG of pixels that are four bytes each, row by row from the image's first row
    public static byte[] Png(ReadOnlySpan<byte> pixels, int width, int height)
    {
      using var packed = new MemoryStream();
      using (var zlib = new ZLibStream(packed, CompressionLevel.Optimal, true))
      {
        int row = width * 4;
        for (int y = 0; y < height; y++)
        {
          /// a row begins with how it is filtered: not at all
          zlib.WriteByte(0);
          zlib.Write(pixels.Slice(y * row, row));
        }
      }

      using var file = new MemoryStream();
      file.Write(stackalloc byte[] { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A });
      Span<byte> head = stackalloc byte[13];
      head.Clear();
      BinaryPrimitives.WriteInt32BigEndian(head, width);
      BinaryPrimitives.WriteInt32BigEndian(head.Slice(4), height);
      /// eight bits a channel; red, green, blue and how solid
      head[8] = 8;
      head[9] = 6;
      Chunk(file, "IHDR", head);
      Chunk(file, "IDAT", packed.GetBuffer().AsSpan(0, (int)packed.Length));
      Chunk(file, "IEND", ReadOnlySpan<byte>.Empty);
      return file.ToArray();
    }

    /// a WAV of 32-bit float samples, a frame after a frame
    public static byte[] Wav(ReadOnlySpan<float> samples, int channels, int sample_rate)
    {
      const int kHead = 56;
      int data = samples.Length * sizeof(float);
      byte[] file = new byte[kHead + data];
      Span<byte> at = file;
      Encoding.ASCII.GetBytes("RIFF", at);
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(4), kHead - 8 + data);
      Encoding.ASCII.GetBytes("WAVEfmt ", at.Slice(8));
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(16), 16);
      /// 3 is IEEE float
      BinaryPrimitives.WriteInt16LittleEndian(at.Slice(20), 3);
      BinaryPrimitives.WriteInt16LittleEndian(at.Slice(22), (short)channels);
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(24), sample_rate);
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(28), sample_rate * channels * sizeof(float));
      BinaryPrimitives.WriteInt16LittleEndian(at.Slice(32), (short)(channels * sizeof(float)));
      BinaryPrimitives.WriteInt16LittleEndian(at.Slice(34), 32);
      /// a file that is not whole numbers says how many frames it has
      Encoding.ASCII.GetBytes("fact", at.Slice(36));
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(40), 4);
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(44), samples.Length / channels);
      Encoding.ASCII.GetBytes("data", at.Slice(48));
      BinaryPrimitives.WriteInt32LittleEndian(at.Slice(52), data);
      MemoryMarshal.AsBytes(samples).CopyTo(at.Slice(kHead));
      return file;
    }

    /// a binary glTF of one mesh: a primitive for each part, which begins at the triangle
    ///  part_firsts names (none is one part of every triangle). a triangle names points
    ///  the mesh has
    public static byte[] Glb(string name, List<Vertex> vertices, List<Index> indices, List<int> part_firsts)
    {
      const int kFloat = 5126;
      const int kUnsignedInt = 5125;
      int points = vertices.Count;
      int positions_at = 0;
      int normals_at = positions_at + points * 12;
      int tangents_at = normals_at + points * 12;
      int coords_at = tangents_at + points * 16;
      int indices_at = coords_at + points * 8;
      byte[] data = new byte[indices_at + indices.Count * 12];
      Span<byte> at = data;

      Vec3 min = points > 0 ? vertices[0].Position : new Vec3(0f, 0f, 0f);
      Vec3 max = min;
      for (int i = 0; i < points; i++)
      {
        Vertex vertex = vertices[i];
        Vec3 p = vertex.Position;
        Vec3 n = vertex.Normal;
        Vec3 t = vertex.Tangent;
        Vec3 b = vertex.Bitangent;
        min = new Vec3(MathF.Min(min.X, p.X), MathF.Min(min.Y, p.Y), MathF.Min(min.Z, p.Z));
        max = new Vec3(MathF.Max(max.X, p.X), MathF.Max(max.Y, p.Y), MathF.Max(max.Z, p.Z));
        Put(at, positions_at + i * 12, p.X, p.Y, p.Z);
        Put(at, normals_at + i * 12, n.X, n.Y, n.Z);
        Put(at, tangents_at + i * 16, t.X, t.Y, t.Z);
        /// the fourth number says which side the bitangent is on
        float side = (n.Y * t.Z - n.Z * t.Y) * b.X + (n.Z * t.X - n.X * t.Z) * b.Y + (n.X * t.Y - n.Y * t.X) * b.Z;
        BinaryPrimitives.WriteSingleLittleEndian(at.Slice(tangents_at + i * 16 + 12), side < 0f ? -1f : 1f);
        BinaryPrimitives.WriteSingleLittleEndian(at.Slice(coords_at + i * 8), vertex.TexCoord.X);
        BinaryPrimitives.WriteSingleLittleEndian(at.Slice(coords_at + i * 8 + 4), vertex.TexCoord.Y);
      }
      for (int i = 0; i < indices.Count; i++)
      {
        BinaryPrimitives.WriteInt32LittleEndian(at.Slice(indices_at + i * 12), indices[i].VertexIndex1);
        BinaryPrimitives.WriteInt32LittleEndian(at.Slice(indices_at + i * 12 + 4), indices[i].VertexIndex2);
        BinaryPrimitives.WriteInt32LittleEndian(at.Slice(indices_at + i * 12 + 8), indices[i].VertexIndex3);
      }

      /// each part as its first triangle and how many it has
      var parts = new List<(int first, int count)>();
      for (int i = 0; i < Math.Max(part_firsts.Count, 1); i++)
      {
        int first = part_firsts.Count > 0 ? part_firsts[i] : 0;
        int end = i + 1 < part_firsts.Count ? part_firsts[i + 1] : indices.Count;
        if (end > first)
        {
          parts.Add((first, end - first));
        }
      }

      using var json = new MemoryStream();
      using (var w = new Utf8JsonWriter(json))
      {
        w.WriteStartObject();
        w.WriteStartObject("asset");
        w.WriteString("version", "2.0");
        w.WriteString("generator", "Other Environment");
        w.WriteEndObject();
        w.WriteNumber("scene", 0);
        w.WriteStartArray("scenes");
        w.WriteStartObject();
        w.WriteStartArray("nodes");
        w.WriteNumberValue(0);
        w.WriteEndArray();
        w.WriteEndObject();
        w.WriteEndArray();
        w.WriteStartArray("nodes");
        w.WriteStartObject();
        w.WriteString("name", name);
        w.WriteNumber("mesh", 0);
        w.WriteEndObject();
        w.WriteEndArray();

        /// a material of its own for each part, or a reader makes one part of them all
        w.WriteStartArray("materials");
        for (int i = 0; i < parts.Count; i++)
        {
          w.WriteStartObject();
          w.WriteString("name", $"{name}-{i}");
          /// glTF's own default is a metal
          w.WriteStartObject("pbrMetallicRoughness");
          w.WriteNumber("metallicFactor", 0);
          w.WriteEndObject();
          w.WriteEndObject();
        }
        w.WriteEndArray();

        w.WriteStartArray("meshes");
        w.WriteStartObject();
        w.WriteString("name", name);
        w.WriteStartArray("primitives");
        for (int i = 0; i < parts.Count; i++)
        {
          w.WriteStartObject();
          w.WriteStartObject("attributes");
          w.WriteNumber("POSITION", 0);
          w.WriteNumber("NORMAL", 1);
          w.WriteNumber("TANGENT", 2);
          w.WriteNumber("TEXCOORD_0", 3);
          w.WriteEndObject();
          w.WriteNumber("indices", 4 + i);
          w.WriteNumber("material", i);
          w.WriteEndObject();
        }
        w.WriteEndArray();
        w.WriteEndObject();
        w.WriteEndArray();

        w.WriteStartArray("buffers");
        w.WriteStartObject();
        w.WriteNumber("byteLength", data.Length);
        w.WriteEndObject();
        w.WriteEndArray();

        w.WriteStartArray("bufferViews");
        View(w, positions_at, points * 12, 34962);
        View(w, normals_at, points * 12, 34962);
        View(w, tangents_at, points * 16, 34962);
        View(w, coords_at, points * 8, 34962);
        View(w, indices_at, indices.Count * 12, 34963);
        w.WriteEndArray();

        w.WriteStartArray("accessors");
        w.WriteStartObject();
        w.WriteNumber("bufferView", 0);
        w.WriteNumber("componentType", kFloat);
        w.WriteNumber("count", points);
        w.WriteString("type", "VEC3");
        Three(w, "min", min);
        Three(w, "max", max);
        w.WriteEndObject();
        Accessor(w, 1, 0, kFloat, points, "VEC3");
        Accessor(w, 2, 0, kFloat, points, "VEC4");
        Accessor(w, 3, 0, kFloat, points, "VEC2");
        foreach ((int first, int count) in parts)
        {
          Accessor(w, 4, first * 12, kUnsignedInt, count * 3, "SCALAR");
        }
        w.WriteEndArray();
        w.WriteEndObject();
      }

      /// a chunk's length is a multiple of four: the text is filled out with spaces
      int text = (int)json.Length;
      int text_filled = (text + 3) / 4 * 4;
      byte[] file = new byte[12 + 8 + text_filled + 8 + data.Length];
      Span<byte> o = file;
      BinaryPrimitives.WriteUInt32LittleEndian(o, 0x46546C67u);
      BinaryPrimitives.WriteInt32LittleEndian(o.Slice(4), 2);
      BinaryPrimitives.WriteInt32LittleEndian(o.Slice(8), file.Length);
      BinaryPrimitives.WriteInt32LittleEndian(o.Slice(12), text_filled);
      BinaryPrimitives.WriteUInt32LittleEndian(o.Slice(16), 0x4E4F534Au);
      json.GetBuffer().AsSpan(0, text).CopyTo(o.Slice(20));
      o.Slice(20 + text, text_filled - text).Fill((byte)' ');
      BinaryPrimitives.WriteInt32LittleEndian(o.Slice(20 + text_filled), data.Length);
      BinaryPrimitives.WriteUInt32LittleEndian(o.Slice(24 + text_filled), 0x004E4942u);
      data.CopyTo(o.Slice(28 + text_filled));
      return file;
    }

    private static void Put(Span<byte> at, int offset, float x, float y, float z)
    {
      BinaryPrimitives.WriteSingleLittleEndian(at.Slice(offset), x);
      BinaryPrimitives.WriteSingleLittleEndian(at.Slice(offset + 4), y);
      BinaryPrimitives.WriteSingleLittleEndian(at.Slice(offset + 8), z);
    }

    private static void View(Utf8JsonWriter w, int offset, int length, int target)
    {
      w.WriteStartObject();
      w.WriteNumber("buffer", 0);
      w.WriteNumber("byteOffset", offset);
      w.WriteNumber("byteLength", length);
      w.WriteNumber("target", target);
      w.WriteEndObject();
    }

    private static void Accessor(Utf8JsonWriter w, int view, int offset, int component, int count, string type)
    {
      w.WriteStartObject();
      w.WriteNumber("bufferView", view);
      w.WriteNumber("byteOffset", offset);
      w.WriteNumber("componentType", component);
      w.WriteNumber("count", count);
      w.WriteString("type", type);
      w.WriteEndObject();
    }

    private static void Three(Utf8JsonWriter w, string name, Vec3 value)
    {
      w.WriteStartArray(name);
      w.WriteNumberValue(value.X);
      w.WriteNumberValue(value.Y);
      w.WriteNumberValue(value.Z);
      w.WriteEndArray();
    }

    private static void Chunk(Stream file, string kind, ReadOnlySpan<byte> data)
    {
      Span<byte> four = stackalloc byte[4];
      BinaryPrimitives.WriteInt32BigEndian(four, data.Length);
      file.Write(four);
      Span<byte> name = stackalloc byte[4];
      Encoding.ASCII.GetBytes(kind, name);
      file.Write(name);
      file.Write(data);
      /// over the chunk's name and what it holds
      BinaryPrimitives.WriteUInt32BigEndian(four, Crc(Crc(0xFFFFFFFFu, name), data) ^ 0xFFFFFFFFu);
      file.Write(four);
    }

    private static uint Crc(uint crc, ReadOnlySpan<byte> bytes)
    {
      foreach (byte one in bytes)
      {
        crc = crc_table[(crc ^ one) & 0xFF] ^ (crc >> 8);
      }
      return crc;
    }

    private static uint[] MakeCrcTable()
    {
      uint[] table = new uint[256];
      for (uint n = 0; n < 256; n++)
      {
        uint c = n;
        for (int k = 0; k < 8; k++)
        {
          c = (c & 1) != 0 ? kCrcPolynomial ^ (c >> 1) : c >> 1;
        }
        table[n] = c;
      }
      return table;
    }
  }
}
