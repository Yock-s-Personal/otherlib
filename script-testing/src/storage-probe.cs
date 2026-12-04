using System;
using Other;

/// what a game keeps as C# has it, for the suite to put beside what Lua and a program
///  did. everything is kept in the store "settings" and the file "notes.txt"
public static class StorageProbe
{
  private static Store Settings => Storage.Open("settings");

  /// each kind of value set: 1 when every one was taken
  public static int SetAll()
  {
    Store settings = Settings;
    bool taken = settings.SetInt("lives", 3);
    taken &= settings.SetFloat("volume", 0.25f);
    taken &= settings.SetBool("muted", true);
    taken &= settings.SetString("name", "Ada");
    taken &= settings.SetVec2("corner", new Vec2(1f, 2f));
    taken &= settings.SetVec3("place", new Vec3(1f, 2f, 3f));
    taken &= settings.SetVec4("tint", new Vec4(0.5f, 0.25f, 0.125f, 1f));
    return taken ? 1 : 0;
  }

  /// 0 lives, 1 volume, 2 muted, 3 the name is "Ada", 4 to 5 corner, 6 to 8 place,
  ///  9 to 12 tint. each is asked with something else to give when it is not there:
  ///  -1, and "nobody" for the name
  public static float Read(int what)
  {
    Store settings = Settings;
    Vec2 corner = settings.GetVec2("corner", new Vec2(-1f, -1f));
    Vec3 place = settings.GetVec3("place", new Vec3(-1f, -1f, -1f));
    Vec4 tint = settings.GetVec4("tint", new Vec4(-1f, -1f, -1f, -1f));
    return what switch
    {
      0 => settings.GetInt("lives", -1),
      1 => settings.GetFloat("volume", -1f),
      2 => settings.GetBool("muted", false) ? 1f : 0f,
      3 => settings.GetString("name", "nobody") == "Ada" ? 1f : 0f,
      4 => corner.X,
      5 => corner.Y,
      6 => place.X,
      7 => place.Y,
      8 => place.Z,
      9 => tint.X,
      10 => tint.Y,
      11 => tint.Z,
      _ => tint.W,
    };
  }

  /// 0 whether it has lives, 1 lives deleted, 2 every value gone, 3 the store saved,
  ///  4 every changed store saved, 5 a value set in a store with no name
  public static int Do(int what)
  {
    Store settings = Settings;
    return what switch
    {
      0 => settings.Has("lives") ? 1 : 0,
      1 => settings.Delete("lives") ? 1 : 0,
      2 => settings.Clear() ? 1 : 0,
      3 => settings.Save() ? 1 : 0,
      4 => Storage.SaveAll() ? 1 : 0,
      _ => Storage.Open("../outside").SetInt("lives", 3) ? 1 : 0,
    };
  }

  /// 0 a text written, 1 whether the file is there, 2 the text read is what was
  ///  written, 3 bytes written, 4 the bytes read are what was written, 5 the file
  ///  deleted, 6 a file read that is not there gives null, 7 a path written as a name
  public static int File(int what)
  {
    switch (what)
    {
      case 0: return Storage.WriteText("notes.txt", "kept\nfor later") ? 1 : 0;
      case 1: return Storage.HasFile("notes.txt") ? 1 : 0;
      case 2: return Storage.ReadText("notes.txt") == "kept\nfor later" ? 1 : 0;
      case 3: return Storage.WriteBytes("notes.txt", new byte[] { 0, 255, 10, 13, 7 }) ? 1 : 0;
      case 4:
      {
        byte[] read = Storage.ReadBytes("notes.txt");
        return read != null && read.Length == 5 && read[0] == 0 && read[1] == 255 && read[2] == 10 && read[3] == 13 && read[4] == 7 ? 1 : 0;
      }
      case 5: return Storage.DeleteFile("notes.txt") ? 1 : 0;
      case 6: return Storage.ReadText("nothing.txt") == null && Storage.ReadBytes("nothing.txt") == null ? 1 : 0;
      default: return Storage.WriteText("../outside.txt", "no") ? 1 : 0;
    }
  }

  /// a store with nothing in it gives what it was told to give: 1 when each did
  public static int Otherwise()
  {
    Store empty = Storage.Open("empty");
    bool given = !empty.Has("x");
    given &= empty.GetInt("x", 7) == 7;
    given &= empty.GetFloat("x", 0.5f) == 0.5f;
    given &= empty.GetBool("x", true);
    given &= empty.GetString("x", "nobody") == "nobody";
    given &= empty.GetVec2("x", new Vec2(1f, 2f)) == new Vec2(1f, 2f);
    given &= empty.GetVec3("x", new Vec3(1f, 2f, 3f)) == new Vec3(1f, 2f, 3f);
    given &= empty.GetVec4("x", new Vec4(1f, 2f, 3f, 4f)) == new Vec4(1f, 2f, 3f, 4f);
    return given ? 1 : 0;
  }

  /// 0.1 kept as a float, for the file to show as 0.1
  public static int SetTenth() => Settings.SetFloat("tenth", 0.1f) ? 1 : 0;

  /// how long the folder C# is told is, to put beside the one the engine has
  public static int FolderLength() => Storage.Folder.Length;
}
