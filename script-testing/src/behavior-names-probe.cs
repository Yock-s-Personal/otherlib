using Other;

/// what the editor's list of behaviours is made from, asked as the editor asks it
static class BehaviorNamesProbe
{
  private static SceneObject Mark => SceneObject.Find("Mark");

  /// a bit for each: Lua's "Life", C#'s "WaitWalker", that one known to be in both
  ///  languages, and Lua's "WaitWalker"
  public static int Listed()
  {
    int found = 0;
    foreach (BehaviorName name in BehaviorNames.All())
    {
      if (name.Name == "Life" && name.Lua && !name.InBoth && name.Written == "Life")
      {
        found |= 1;
      }
      if (name.Name == "WaitWalker" && !name.Lua)
      {
        found |= 2;
        if (name.InBoth && name.Written == "C#:WaitWalker")
        {
          found |= 4;
        }
      }
      if (name.Name == "WaitWalker" && name.Lua && name.InBoth && name.Written == "lua:WaitWalker")
      {
        found |= 8;
      }
    }
    return found;
  }

  /// how many lines were said of the fields of the Lua behaviour "Warned"
  public static int Notes()
  {
    return BehaviorNames.Notes("Warned").Length;
  }

  public static int Add()
  {
    return BehaviorNames.AddTo(Mark, "Life") && BehaviorNames.AddTo(Mark, "lua:WaitWalker") ? 1 : 0;
  }

  public static int Remove()
  {
    return BehaviorNames.RemoveFrom(Mark, "Life") ? 1 : 0;
  }

  public static int LuaAt(int index)
  {
    return BehaviorNames.IsLuaAt(Mark, index) ? 1 : 0;
  }
}
