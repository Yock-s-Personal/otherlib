using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  public enum ThumbnailState
  {
    /// it is being made
    Waiting = 0,
    Ready,
    /// the file is not an image that can be read
    Failed,
  }

  /// small pictures of image files, made by the editor away from the frame and kept in
  ///  memory. a picture is asked for each frame it is shown: one nobody asks for is not
  ///  made, and the ones not asked for longest are let go
  public static unsafe class Thumbnails
  {
    [NativeFunction("EditorThumbnail")]
    internal static delegate* unmanaged[Cdecl]<byte*, long, int*, int*, int*, ulong> NativeThumbnail;
    [NativeFunction("EditorAssetPicture")]
    internal static delegate* unmanaged[Cdecl]<byte*, long, int*, int*, int*, ulong> NativeAssetPicture;
    [NativeFunction("EditorAssetPictureCounts")]
    internal static delegate* unmanaged[Cdecl]<ulong*, ulong*, ulong*, double*, NativeBool32> NativeAssetPictureCounts;

    /// a small picture has its first row at the top, unlike the engine's own textures
    private static readonly Vec2 kTopLeft = new(0f, 0f);
    private static readonly Vec2 kBottomRight = new(1f, 1f);

    /// the picture of a texture's file. not valid until it is made, and never for a file
    ///  that is no image
    public static UITexture Of(Asset asset, out ThumbnailState state)
    {
      if (asset.IsFolder || asset.Kind != AssetKind.Texture)
      {
        state = ThumbnailState.Failed;
        return default;
      }
      return Of(asset.File, asset.Modified, out state);
    }

    /// the same by where the file is and when it was written: another time is another
    ///  picture, and the one there is stays until the new one is made
    public static UITexture Of(string file, long modified, out ThumbnailState state)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      int width = 0;
      int height = 0;
      int made = 0;
      ulong id = NativeThumbnail(file_utf8.Pointer, modified, &width, &height, &made);
      state = made == (int)ThumbnailState.Ready ? ThumbnailState.Ready : made == (int)ThumbnailState.Waiting ? ThumbnailState.Waiting : ThumbnailState.Failed;
      return UITexture.FromId(id, width, height);
    }

    /// the picture of a material's file, on a ball, or of a model's, whole: drawn by the
    ///  editor as the scene is drawn, one in a frame at most and none while the scene
    ///  plays, and kept until its file is written again. unlike a texture's picture its
    ///  first row is at the bottom, as the engine's own textures are: Textures.Image
    ///  shows it the right way up
    public static UITexture OfDrawn(string file, long modified, out ThumbnailState state)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      int width = 0;
      int height = 0;
      int made = 0;
      ulong id = NativeAssetPicture(file_utf8.Pointer, modified, &width, &height, &made);
      state = made == (int)ThumbnailState.Ready ? ThumbnailState.Ready : made == (int)ThumbnailState.Waiting ? ThumbnailState.Waiting : ThumbnailState.Failed;
      return UITexture.FromId(id, width, height);
    }

    /// whether a kind of asset has such a picture
    public static bool IsDrawn(AssetKind kind) => kind == AssetKind.Material || kind == AssetKind.Model;

    /// false when the editor's config turns the drawn pictures off
    public static bool DrawnEnabled
    {
      get
      {
        ulong drawn = 0;
        ulong put_off = 0;
        ulong with_the_ball = 0;
        double spent = 0;
        return NativeAssetPictureCounts(&drawn, &put_off, &with_the_ball, &spent);
      }
    }

    /// how many pictures were drawn since the editor started; in how many frames one that
    ///  was ready waited for a frame with room; in how many one was drawn in the same
    ///  frame as the material editor's ball, which is none; and the milliseconds drawing
    ///  them took of the frames they were drawn in, all together
    public static (ulong Drawn, ulong PutOff, ulong WithTheBall, double SpentMilliseconds) DrawnCounts
    {
      get
      {
        ulong drawn = 0;
        ulong put_off = 0;
        ulong with_the_ball = 0;
        double spent = 0;
        NativeAssetPictureCounts(&drawn, &put_off, &with_the_ball, &spent);
        return (drawn, put_off, with_the_ball, spent);
      }
    }

    /// an item of that size with the picture in the middle of it, as large as it fits
    ///  without being pulled out of shape. a picture that is not valid leaves it empty
    public static void Image(UITexture picture, Vec2 size)
    {
      if (!picture.IsValid || picture.Width <= 0 || picture.Height <= 0)
      {
        UIWidgets.Dummy(size.X, size.Y);
        return;
      }

      float scale = System.MathF.Min(size.X / picture.Width, size.Y / picture.Height);
      var shown = new Vec2(System.MathF.Max(1f, picture.Width * scale), System.MathF.Max(1f, picture.Height * scale));
      Vec2 at = UIWidgets.CursorPos;
      UIWidgets.CursorPos = new Vec2(at.X + (size.X - shown.X) * 0.5f, at.Y + (size.Y - shown.Y) * 0.5f);
      Textures.Image(picture, shown, kTopLeft, kBottomRight);
      /// the item that follows goes where it would after one of the whole size
      UIWidgets.CursorPos = at;
      UIWidgets.Dummy(size.X, size.Y);
    }
  }
}
