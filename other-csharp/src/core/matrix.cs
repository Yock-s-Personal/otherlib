using System;
using System.Runtime.InteropServices;


namespace Other
{
  /// sixteen numbers as the engine holds them, a column after a column: M11 to M14 are
  ///  the first column, and M41 to M43 where it moves a point to. a * b is the engine's
  ///  product: what b does, and then what a does
  [StructLayout(LayoutKind.Sequential)]
  public struct Mat4 : IEquatable<Mat4>
  {
    public float M11;
    public float M12;
    public float M13;
    public float M14;
    public float M21;
    public float M22;
    public float M23;
    public float M24;
    public float M31;
    public float M32;
    public float M33;
    public float M34;
    public float M41;
    public float M42;
    public float M43;
    public float M44;

    public Mat4(float diagonal)
    {
      M11 = diagonal;
      M22 = diagonal;
      M33 = diagonal;
      M44 = diagonal;
    }

    public Mat4(Vec4 diagonal)
    {
      M11 = diagonal.X;
      M22 = diagonal.Y;
      M33 = diagonal.Z;
      M44 = diagonal.W;
    }

    public Mat4(Vec4 row1, Vec4 row2, Vec4 row3, Vec4 row4)
    {
      M11 = row1.X;
      M12 = row1.Y;
      M13 = row1.Z;
      M14 = row1.W;
      M21 = row2.X;
      M22 = row2.Y;
      M23 = row2.Z;
      M24 = row2.W;
      M31 = row3.X;
      M32 = row3.Y;
      M33 = row3.Z;
      M34 = row3.W;
      M41 = row4.X;
      M42 = row4.Y;
      M43 = row4.Z;
      M44 = row4.W;
    }

    public Mat4(float m11, float m12, float m13, float m14,
                float m21, float m22, float m23, float m24,
                float m31, float m32, float m33, float m34,
                float m41, float m42, float m43, float m44)
    {
      M11 = m11;
      M12 = m12;
      M13 = m13;
      M14 = m14;
      M21 = m21;
      M22 = m22;
      M23 = m23;
      M24 = m24;
      M31 = m31;
      M32 = m32;
      M33 = m33;
      M34 = m34;
      M41 = m41;
      M42 = m42;
      M43 = m43;
      M44 = m44;
    }

    public bool Equals(Mat4 other)
    {
      return M11 == other.M11 && M12 == other.M12 && M13 == other.M13 && M14 == other.M14 &&
             M21 == other.M21 && M22 == other.M22 && M23 == other.M23 && M24 == other.M24 &&
             M31 == other.M31 && M32 == other.M32 && M33 == other.M33 && M34 == other.M34 &&
             M41 == other.M41 && M42 == other.M42 && M43 == other.M43 && M44 == other.M44;
    }

    public override bool Equals(object? obj) => obj is Mat4 other && Equals(other);
    public override int GetHashCode() => HashCode.Combine(HashCode.Combine(M11, M12, M13, M14, M21, M22, M23, M24), HashCode.Combine(M31, M32, M33, M34, M41, M42, M43, M44));
    public static bool operator ==(Mat4 left, Mat4 right) => left.Equals(right);
    public static bool operator !=(Mat4 left, Mat4 right) => !left.Equals(right);

    public static readonly Mat4 Identity = new Mat4(1f);

    /// the number in a column and a row, each from 0 to 3
    public float this[int column, int row]
    {
      get
      {
        if (column < 0 || column > 3 || row < 0 || row > 3)
        {
          throw new IndexOutOfRangeException("A Mat4 has columns and rows 0 to 3.");
        }
        unsafe
        {
          Mat4 held = this;
          return (&held.M11)[column * 4 + row];
        }
      }
      set
      {
        if (column < 0 || column > 3 || row < 0 || row > 3)
        {
          throw new IndexOutOfRangeException("A Mat4 has columns and rows 0 to 3.");
        }
        unsafe
        {
          fixed (float* numbers = &M11)
          {
            numbers[column * 4 + row] = value;
          }
        }
      }
    }

    public static unsafe Mat4 operator *(Mat4 left, Mat4 right)
    {
      Mat4 made = default;
      float* a = &left.M11;
      float* b = &right.M11;
      float* m = &made.M11;
      for (int column = 0; column < 4; column++)
      {
        for (int row = 0; row < 4; row++)
        {
          m[column * 4 + row] = a[row] * b[column * 4] + a[4 + row] * b[column * 4 + 1] + a[8 + row] * b[column * 4 + 2] + a[12 + row] * b[column * 4 + 3];
        }
      }
      return made;
    }

    public static Vec4 operator *(Mat4 left, Vec4 right)
    {
      return new Vec4(
        left.M11 * right.X + left.M21 * right.Y + left.M31 * right.Z + left.M41 * right.W,
        left.M12 * right.X + left.M22 * right.Y + left.M32 * right.Z + left.M42 * right.W,
        left.M13 * right.X + left.M23 * right.Y + left.M33 * right.Z + left.M43 * right.W,
        left.M14 * right.X + left.M24 * right.Y + left.M34 * right.Z + left.M44 * right.W);
    }

    /// a place carried by the matrix: turned, sized and moved
    public Vec3 TransformPoint(Vec3 point)
    {
      return new Vec3(
        M11 * point.X + M21 * point.Y + M31 * point.Z + M41,
        M12 * point.X + M22 * point.Y + M32 * point.Z + M42,
        M13 * point.X + M23 * point.Y + M33 * point.Z + M43);
    }

    /// a direction carried by it: turned and sized, and not moved
    public Vec3 TransformDirection(Vec3 direction)
    {
      return new Vec3(
        M11 * direction.X + M21 * direction.Y + M31 * direction.Z,
        M12 * direction.X + M22 * direction.Y + M32 * direction.Z,
        M13 * direction.X + M23 * direction.Y + M33 * direction.Z);
    }

    public Mat4 Transpose()
    {
      return new Mat4(
        M11, M21, M31, M41,
        M12, M22, M32, M42,
        M13, M23, M33, M43,
        M14, M24, M34, M44);
    }

    public unsafe float Determinant()
    {
      Mat4 held = this;
      float* m = &held.M11;
      float a = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
      float b = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
      float c = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
      float d = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
      return m[0] * a + m[1] * b + m[2] * c + m[3] * d;
    }

    /// the matrix that undoes this one. one that cannot be undone, which is one that
    ///  flattens something to nothing, gives the identity
    public unsafe Mat4 Inverse()
    {
      Mat4 held = this;
      Mat4 made = default;
      float* m = &held.M11;
      float* inv = &made.M11;
      inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
      inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
      inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
      inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
      inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
      inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
      inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
      inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
      inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
      inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
      inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
      inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
      inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
      inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
      inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
      inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

      float determinant = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
      if (determinant == 0f)
      {
        return Identity;
      }
      float over = 1f / determinant;
      for (int i = 0; i < 16; i++)
      {
        inv[i] *= over;
      }
      return made;
    }

    public static Mat4 Translate(Vec3 by)
    {
      Mat4 made = Identity;
      made.M41 = by.X;
      made.M42 = by.Y;
      made.M43 = by.Z;
      return made;
    }

    public static Mat4 Rotate(Quaternion by) => TRS(Vec3.Zero, by, Vec3.One);

    public static Mat4 Scale(Vec3 by)
    {
      Mat4 made = Identity;
      made.M11 = by.X;
      made.M22 = by.Y;
      made.M33 = by.Z;
      return made;
    }

    /// what sizes a thing, then turns it, then puts it at a place
    public static Mat4 TRS(Vec3 position, Quaternion rotation, Vec3 scale)
    {
      float x = rotation.X, y = rotation.Y, z = rotation.Z, w = rotation.W;
      return new Mat4(
        (1f - 2f * (y * y + z * z)) * scale.X, 2f * (x * y + w * z) * scale.X, 2f * (x * z - w * y) * scale.X, 0f,
        2f * (x * y - w * z) * scale.Y, (1f - 2f * (x * x + z * z)) * scale.Y, 2f * (y * z + w * x) * scale.Y, 0f,
        2f * (x * z + w * y) * scale.Z, 2f * (y * z - w * x) * scale.Z, (1f - 2f * (x * x + y * y)) * scale.Z, 0f,
        position.X, position.Y, position.Z, 1f);
    }

    /// the place, the turn and the size the matrix was made of. false, with no turn,
    ///  when it sizes something to nothing; one that slants has no such three and is
    ///  read as near as they come
    public bool Decompose(out Vec3 position, out Quaternion rotation, out Vec3 scale)
    {
      position = new Vec3(M41, M42, M43);
      Vec3 r = new Vec3(M11, M12, M13);
      Vec3 u = new Vec3(M21, M22, M23);
      Vec3 f = new Vec3(M31, M32, M33);
      scale = new Vec3(r.Length(), u.Length(), f.Length());
      rotation = Quaternion.Identity;
      if (scale.X <= 0f || scale.Y <= 0f || scale.Z <= 0f)
      {
        return false;
      }
      r /= scale.X;
      u /= scale.Y;
      f /= scale.Z;

      /// the turn whose matrix has r, u and f as its columns
      float trace = r.X + u.Y + f.Z;
      if (trace > 0f)
      {
        float s = MathF.Sqrt(trace + 1f) * 2f;
        rotation = new Quaternion((u.Z - f.Y) / s, (f.X - r.Z) / s, (r.Y - u.X) / s, s * 0.25f);
      }
      else if (r.X > u.Y && r.X > f.Z)
      {
        float s = MathF.Sqrt(1f + r.X - u.Y - f.Z) * 2f;
        rotation = new Quaternion(s * 0.25f, (u.X + r.Y) / s, (f.X + r.Z) / s, (u.Z - f.Y) / s);
      }
      else if (u.Y > f.Z)
      {
        float s = MathF.Sqrt(1f + u.Y - r.X - f.Z) * 2f;
        rotation = new Quaternion((u.X + r.Y) / s, s * 0.25f, (f.Y + u.Z) / s, (f.X - r.Z) / s);
      }
      else
      {
        float s = MathF.Sqrt(1f + f.Z - r.X - u.Y) * 2f;
        rotation = new Quaternion((f.X + r.Z) / s, (f.Y + u.Z) / s, s * 0.25f, (r.Y - u.X) / s);
      }
      return true;
    }

    public override string ToString() => $"Mat4([{M11}, {M12}, {M13}, {M14}], [{M21}, {M22}, {M23}, {M24}], [{M31}, {M32}, {M33}, {M34}], [{M41}, {M42}, {M43}, {M44}])";
  }
}