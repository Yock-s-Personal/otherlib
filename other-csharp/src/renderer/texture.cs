using System;
using System.Buffers;
using OtherCsBindings;

namespace Other
{
  /// how a texture is read between its pixels
  public enum TextureFilter
  {
    Linear = 0,
    Nearest,
  }

  /// what a texture gives past its edges
  public enum TextureWrap
  {
    Repeat = 0,
    Clamp,
    Mirror,
  }

  /// a texture a script makes. its pixels are kept here, four bytes each (red, green, blue
  ///  and how solid), row by row as an image file has them, and Apply gives them to the
  ///  engine. its name is its asset: made again under a name, it is the same texture with
  ///  the new pixels, and everything drawn with it shows them
  public sealed unsafe class Texture
  {
    [NativeFunction("TexturePath")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativePath;
    [NativeFunction("TextureApply")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, int, byte*, int, int, int, ulong> NativeApply;
    [NativeFunction("TextureApplyRect")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, int, int, int, byte*, NativeBool32> NativeApplyRect;
    [NativeFunction("TextureReadFile")]
    internal static delegate* unmanaged[Cdecl]<byte*, int*, int*, NativeBool32> NativeReadFile;
    [NativeFunction("TextureTakeRead")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, void> NativeTakeRead;
    [NativeFunction("TextureRelease")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeRelease;
    [NativeFunction("TextureReadBack")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32, NativeBool32> NativeReadBack;
    [NativeFunction("TextureTakeReadBack")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, int, float*, int, int> NativeTakeReadBack;

    private byte[] pixels;
    private ulong asset_id;
    /// its size or how it is read has changed since it was applied: a rectangle is not enough
    private bool whole_needed = true;
    private TextureFilter filter = TextureFilter.Linear;
    private TextureWrap wrap = TextureWrap.Repeat;
    private bool mipmaps = true;
    private bool read_back_asked;
    private bool read_back_depth;
    private float[] depth = Array.Empty<float>();

    /// every pixel clear and black until it is set
    public Texture(string name, int width, int height)
    {
      if (string.IsNullOrEmpty(name))
      {
        throw new ArgumentException("A texture has a name.", nameof(name));
      }
      if (width <= 0 || height <= 0)
      {
        throw new ArgumentOutOfRangeException(nameof(width), $"A texture of {width} by {height} has no pixels.");
      }
      Name = name;
      Width = width;
      Height = height;
      pixels = new byte[width * height * 4];
    }

    /// a texture of its own with the pixels of an image file, which is read while the call
    ///  waits. the path is read as any asset path is: it may name a mount. the file's own
    ///  texture, if it is loaded, is another and is not changed. null, with why in the log,
    ///  when there is no image there
    public static Texture? FromFile(string name, string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      int width = 0;
      int height = 0;
      bool read = NativeReadFile(path_utf8.Pointer, &width, &height);
      if (!read)
      {
        return null;
      }
      var made = new Texture(name, width, height);
      fixed (byte* into = made.pixels)
      {
        NativeTakeRead(into, made.pixels.Length);
      }
      return made;
    }

    public string Name { get; }
    /// in pixels
    public int Width { get; private set; }
    public int Height { get; private set; }

    /// each of these is the texture's from the next Apply of all of it
    public TextureFilter Filter { get => filter; set { whole_needed |= filter != value; filter = value; } }
    public TextureWrap Wrap { get => wrap; set { whole_needed |= wrap != value; wrap = value; } }
    /// smaller copies made of it for when it is drawn small. they are made again each time
    ///  its pixels change: turn them off for a texture that changes every frame
    public bool Mipmaps { get => mipmaps; set { whole_needed |= mipmaps != value; mipmaps = value; } }

    /// what a material's slot, a UI image or any other place a texture is named takes for
    ///  it. it is the same before the texture is applied as after
    public string Path
    {
      get
      {
        using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        return Utf8Arg.Read(NativePath(name_utf8.Pointer));
      }
    }

    /// the asset the engine holds it as. 0 until it is applied, and after Release
    public ulong AssetId => asset_id;
    public bool Applied => asset_id != 0;

    /// every pixel, four bytes each, a row after another from the first. what is written
    ///  here is the texture's at the next Apply
    public Span<byte> Bytes => pixels;

    public Color GetPixel(int x, int y)
    {
      int at = Offset(x, y);
      return Color.FromBytes(pixels[at], pixels[at + 1], pixels[at + 2], pixels[at + 3]);
    }

    public void SetPixel(int x, int y, Color color)
    {
      int at = Offset(x, y);
      pixels[at] = ToByte(color.R);
      pixels[at + 1] = ToByte(color.G);
      pixels[at + 2] = ToByte(color.B);
      pixels[at + 3] = ToByte(color.A);
    }

    public void Fill(Color color)
    {
      byte r = ToByte(color.R);
      byte g = ToByte(color.G);
      byte b = ToByte(color.B);
      byte a = ToByte(color.A);
      for (int at = 0; at < pixels.Length; at += 4)
      {
        pixels[at] = r;
        pixels[at + 1] = g;
        pixels[at + 2] = b;
        pixels[at + 3] = a;
      }
    }

    /// gives all of it to the engine. false where nothing is drawn, as on a server
    public bool Apply()
    {
      using var name_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
      ulong made = 0;
      fixed (byte* from = pixels)
      {
        made = NativeApply(name_utf8.Pointer, Width, Height, from, (int)filter, (int)wrap, mipmaps ? 1 : 0);
      }
      if (made == 0)
      {
        return false;
      }
      asset_id = made;
      whole_needed = false;
      return true;
    }

    /// gives the pixels of a rectangle only, which is less to send for a small change in a
    ///  large texture. all of it is given instead when it has not been applied before
    public bool Apply(int x, int y, int width, int height)
    {
      if (x < 0 || y < 0 || width <= 0 || height <= 0 || x + width > Width || y + height > Height)
      {
        throw new ArgumentOutOfRangeException(nameof(x), $"A rectangle of {width} by {height} at ({x}, {y}) is not inside a texture of {Width} by {Height}.");
      }
      if (asset_id == 0 || whole_needed)
      {
        return Apply();
      }

      int row_bytes = width * 4;
      byte[] part = ArrayPool<byte>.Shared.Rent(row_bytes * height);
      try
      {
        for (int row = 0; row < height; row++)
        {
          System.Buffer.BlockCopy(pixels, ((y + row) * Width + x) * 4, part, row * row_bytes, row_bytes);
        }
        bool written = false;
        fixed (byte* from = part)
        {
          written = NativeApplyRect(asset_id, x, y, width, height, from);
        }
        /// it is still on its way to the renderer, or was let go by something else
        return written || Apply();
      }
      finally
      {
        ArrayPool<byte>.Shared.Return(part);
      }
    }

    /// another size, every pixel clear and black again
    public void Resize(int width, int height)
    {
      if (width <= 0 || height <= 0)
      {
        throw new ArgumentOutOfRangeException(nameof(width), $"A texture of {width} by {height} has no pixels.");
      }
      Width = width;
      Height = height;
      pixels = new byte[width * height * 4];
      depth = Array.Empty<float>();
      whole_needed = true;
    }

    /// the engine lets it go, and what was drawn with it is drawn without it. its pixels
    ///  stay here: Apply makes it again
    public void Release()
    {
      if (asset_id != 0)
      {
        NativeRelease(asset_id);
        asset_id = 0;
        whole_needed = true;
      }
    }

    /// asks for what the engine holds for the texture to be brought into Bytes: after
    ///  CameraComponent.RenderTo, the camera's picture. it comes a frame or two later,
    ///  so that no frame waits for it: ReadBackDone says when. with depth, Depth is how
    ///  far each pixel of that picture is. asked in the frame of RenderTo, it waits for
    ///  the camera to have drawn; asked again, what was on its way is let go. false,
    ///  with why in the log, for a texture not applied, and where nothing is drawn
    public bool ReadBack(bool depth = false)
    {
      if (asset_id == 0)
      {
        Logger.LogError($"The texture '{Name}' is not applied: the engine holds nothing to read back.");
        return false;
      }
      read_back_asked = NativeReadBack(asset_id, depth);
      read_back_depth = read_back_asked && depth;
      return read_back_asked;
    }

    /// one is asked and has not come
    public bool ReadBackPending => read_back_asked;

    /// true once, when what was asked has come: Bytes are the engine's picture from then,
    ///  and Depth its depth. the engine's picture is not changed: Apply would put these
    ///  same pixels over it. false while it is on its way, and when none is asked
    public bool ReadBackDone()
    {
      if (!read_back_asked)
      {
        return false;
      }
      float[] far = read_back_depth ? new float[Width * Height] : Array.Empty<float>();
      int came;
      fixed (byte* into = pixels)
      fixed (float* into_depth = far)
      {
        came = NativeTakeReadBack(asset_id, into, pixels.Length, into_depth, far.Length);
      }
      if (came == 0)
      {
        return false;
      }
      read_back_asked = false;
      if (came != 1)
      {
        Logger.LogError($"The texture '{Name}' was not read back: it was let go or made another size since it was asked.");
        return false;
      }
      depth = far;
      return true;
    }

    /// how far ahead of its camera each pixel of the picture last read back with depth
    ///  is, in the scene's units along the way the camera looks: a number a pixel, a row
    ///  after another from the first, and the camera's far plane where nothing was drawn.
    ///  empty until one has come
    public ReadOnlySpan<float> Depth => depth;

    /// the pixels kept here as the bytes of a PNG file
    public byte[] EncodePng()
    {
      return FileEncoders.Png(pixels, Width, Height);
    }

    /// writes the pixels kept here as a PNG, at a path Assets.WriteBytes writes by. what
    ///  a camera draws into the texture is the engine's and is in it only after a
    ///  ReadBack has come. empty when it was written; otherwise why it was not
    public string Save(string path)
    {
      return Assets.WriteBytes(path, EncodePng());
    }

    private int Offset(int x, int y)
    {
      if (x < 0 || y < 0 || x >= Width || y >= Height)
      {
        throw new ArgumentOutOfRangeException(nameof(x), $"({x}, {y}) is not inside a texture of {Width} by {Height}.");
      }
      return (y * Width + x) * 4;
    }

    private static byte ToByte(float value)
    {
      return (byte)System.Math.Clamp(System.MathF.Round(value * 255f), 0f, 255f);
    }
  }
}
