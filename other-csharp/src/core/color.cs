using System;
using System.Runtime.InteropServices;

namespace Other
{
  /// a colour as four numbers from 0 to 1: red, green, blue, and how solid it is. it goes
  ///  wherever a Vec4 or a Vec3 is taken, and either is taken as one
  [StructLayout(LayoutKind.Sequential)]
  public struct Color : IEquatable<Color>
  {
    public float R;
    public float G;
    public float B;
    public float A;

    public Color(float r, float g, float b, float a = 1f)
    {
      R = r;
      G = g;
      B = b;
      A = a;
    }

    public static Color White => new Color(1f, 1f, 1f);
    public static Color Black => new Color(0f, 0f, 0f);
    public static Color Red => new Color(1f, 0f, 0f);
    public static Color Green => new Color(0f, 1f, 0f);
    public static Color Blue => new Color(0f, 0f, 1f);
    public static Color Yellow => new Color(1f, 1f, 0f);
    public static Color Cyan => new Color(0f, 1f, 1f);
    public static Color Magenta => new Color(1f, 0f, 1f);
    public static Color Gray => new Color(0.5f, 0.5f, 0.5f);
    public static Color Clear => new Color(0f, 0f, 0f, 0f);

    public static implicit operator Vec4(Color color) => new Vec4(color.R, color.G, color.B, color.A);
    public static implicit operator Vec3(Color color) => new Vec3(color.R, color.G, color.B);
    public static implicit operator Color(Vec4 value) => new Color(value.X, value.Y, value.Z, value.W);
    public static implicit operator Color(Vec3 value) => new Color(value.X, value.Y, value.Z);

    public static Color FromBytes(byte r, byte g, byte b, byte a = 255) => new Color(r / 255f, g / 255f, b / 255f, a / 255f);

    /// from a hue, how strong it is and how bright, each from 0 to 1. the hue goes round
    public static Color FromHSV(float hue, float saturation, float value)
    {
      float sixth = Mathf.Repeat(hue, 1f) * 6f;
      float part = sixth - MathF.Floor(sixth);
      float p = value * (1f - saturation);
      float q = value * (1f - saturation * part);
      float t = value * (1f - saturation * (1f - part));
      switch ((int)MathF.Floor(sixth) % 6)
      {
        case 0: return new Color(value, t, p);
        case 1: return new Color(q, value, p);
        case 2: return new Color(p, value, t);
        case 3: return new Color(p, q, value);
        case 4: return new Color(t, p, value);
        default: return new Color(value, p, q);
      }
    }

    public static Color Lerp(Color a, Color b, float t)
    {
      t = Mathf.Clamp01(t);
      return new Color(a.R + (b.R - a.R) * t, a.G + (b.G - a.G) * t, a.B + (b.B - a.B) * t, a.A + (b.A - a.A) * t);
    }

    public Color WithAlpha(float alpha) => new Color(R, G, B, alpha);

    public bool Equals(Color other) => R == other.R && G == other.G && B == other.B && A == other.A;
    public override bool Equals(object? obj) => obj is Color other && Equals(other);
    public override int GetHashCode() => HashCode.Combine(R, G, B, A);
    public static bool operator ==(Color left, Color right) => left.Equals(right);
    public static bool operator !=(Color left, Color right) => !left.Equals(right);

    public override string ToString() => $"Color({R}, {G}, {B}, {A})";
  }
}
