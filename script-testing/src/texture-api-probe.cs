using System;
using Other;

/// a texture and a material a script makes, as C# has them, for the suite to ask. the scene
///  it is asked in has a "Walker" drawn with a material of a file
public static class TextureApiProbe
{
  public const string kTexturePath = "assets://textures/probe-checker.texture";
  public const string kOwnPath = "assets://materials/probe-own.material";

  private static Texture made;
  private static Material own;

  private static SceneObject Walker => SceneObject.Find("Walker");

  /// a checker of that size, applied: 0 when it was refused
  public static int Make(int width, int height)
  {
    made = new Texture("probe-checker", width, height);
    for (int y = 0; y < height; y++)
    {
      for (int x = 0; x < width; x++)
      {
        made.SetPixel(x, y, (x + y) % 2 == 0 ? Color.White : Color.Black);
      }
    }
    return made.Apply() && made.AssetId != 0 ? 1 : 0;
  }

  public static int PathIs() => made.Path == kTexturePath ? 1 : 0;
  public static float Red(int x, int y) => made.GetPixel(x, y).R;
  public static int ByteCount() => made.Bytes.Length;

  /// a rectangle of it made red and given alone
  public static int ApplyBand(int x, int y, int width, int height)
  {
    for (int row = y; row < y + height; row++)
    {
      for (int column = x; column < x + width; column++)
      {
        made.SetPixel(column, row, Color.Red);
      }
    }
    return made.Apply(x, y, width, height) ? 1 : 0;
  }

  public static int Resize(int width, int height)
  {
    made.Resize(width, height);
    made.Fill(Color.Blue);
    return made.Apply() ? 1 : 0;
  }

  public static int Release()
  {
    made.Release();
    return made.AssetId == 0 && !made.Applied ? 1 : 0;
  }

  /// 1 when a rectangle that is not inside the texture is refused as C# refuses
  public static int OutsideIsRefused()
  {
    try
    {
      made.Apply(0, 0, made.Width + 1, 1);
      return 0;
    }
    catch (ArgumentOutOfRangeException)
    {
      return 1;
    }
  }

  /// the walker's material copied under a name, the texture put in a slot of the copy, and
  ///  the walker drawn with the copy
  public static int CopyAndTexture()
  {
    Material shared = Material.Of(Walker);
    own = shared?.Copy("probe-own");
    if (own == null || !own.SetTexture("albedo", made))
    {
      return 0;
    }
    Walker.GetComponent<RenderComponent>().Material = own.Path;
    return 1;
  }

  public static int OwnPathIs() => own.Path == kOwnPath ? 1 : 0;
  public static int SlotIsTheTexture() => own.GetTexture("albedo") == made.Path ? 1 : 0;
  public static int WalkerHasOwn() => Material.Of(Walker)?.Path == kOwnPath ? 1 : 0;
  public static float OwnRoughness() => own.GetFloat("roughness", -1f);
  public static int SetOwnRoughness(float value) => own.Set("roughness", value) ? 1 : 0;
  public static int ClearSlot() => own.ClearTexture("albedo") && own.GetTexture("albedo") == "" ? 1 : 0;
  public static int SetSlotToNothing() => own.SetTexture("albedo", "heldassets://nothing.png") ? 1 : 0;
  public static int ReleaseOwn() => own.Release() ? 1 : 0;

  /// a material made of nothing says what it is told, at once
  public static float MadeNew(float roughness)
  {
    var plain = new Material("probe-plain");
    return plain.Set("roughness", roughness) ? plain.GetFloat("roughness", -1f) : -2f;
  }
}
