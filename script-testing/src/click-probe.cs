using Other;

/// methods a button of the game's UI can be given to run, and what the suite asks about
///  how they are found and run
public static class ClickProbe
{
  private static string last = "";

  [CallbackBinding("Probe.Click")]
  public static void Click(SceneObject clicked)
  {
    last = clicked == null ? "click of none" : $"click of {clicked.ObjectID}";
  }

  [CallbackBinding("Probe.ClickPlain")]
  private static void Plain()
  {
    last = "plain";
  }

  /// marked, and a scene change's and not a click's: it takes two names
  [CallbackBinding("Probe.ClickNames")]
  public static void Names(string from, string to)
  {
    last = "names";
  }

  /// not marked: a click still runs it by where it is written
  public static void Unmarked(SceneObject clicked)
  {
    last = "unmarked";
  }

  public static void Throws(SceneObject clicked)
  {
    throw new System.InvalidOperationException("a click's function that fails");
  }

  public static void Forget()
  {
    last = "";
  }

  /// 1 when the last of these to run was that one: 0 Click with no object, 1 Plain,
  ///  2 Unmarked, 3 none of them
  public static int LastWas(int which)
  {
    string expected = which switch
    {
      0 => "click of none",
      1 => "plain",
      2 => "unmarked",
      _ => "",
    };
    return last == expected ? 1 : 0;
  }
}
