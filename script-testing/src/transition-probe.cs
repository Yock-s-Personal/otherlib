using System.Collections.Generic;
using Other;

/// methods a transition of the scene graph can be hooked to, and what the suite asks about
///  how they are found and run
public static class TransitionProbe
{
  private static string last = "";

  [CallbackBinding("Probe.Leave")]
  public static void Leave(string from, string to)
  {
    last = $"leave {from} {to}";
  }

  [CallbackBinding("Probe.Plain")]
  private static void Plain()
  {
    last = "plain";
  }

  /// marked, and not something a transition can run: it takes a number
  [CallbackBinding("Probe.Number")]
  public static void Number(int number)
  {
    last = "number";
  }

  /// not marked: a transition still runs it by where it is written
  public static void Unmarked(string from, string to)
  {
    last = $"unmarked {from} {to}";
  }

  public static void Forget()
  {
    last = "";
  }

  /// 1 when the last of these to run was that one: 0 Leave from A to B, 1 Plain,
  ///  2 Unmarked from A to B, 3 none of them
  public static int LastWas(int which)
  {
    string expected = which switch
    {
      0 => "leave A B",
      1 => "plain",
      2 => "unmarked A B",
      _ => "",
    };
    return last == expected ? 1 : 0;
  }

  /// what a transition can be given by name: bit 0 Probe.Leave is listed, bit 1
  ///  Probe.Plain, bit 2 Probe.Number, bit 3 Math.Square, bit 4 a name is there twice,
  ///  bit 5 they are not in the order of the alphabet
  public static int Listed()
  {
    List<string> names = Scenes.TransitionCallbacks();
    int answer = 0;
    if (names.Contains("Probe.Leave")) { answer |= 1; }
    if (names.Contains("Probe.Plain")) { answer |= 2; }
    if (names.Contains("Probe.Number")) { answer |= 4; }
    if (names.Contains("Math.Square")) { answer |= 8; }
    for (int i = 1; i < names.Count; i++)
    {
      int order = string.CompareOrdinal(names[i - 1], names[i]);
      if (order == 0) { answer |= 16; }
      if (order > 0) { answer |= 32; }
    }
    return answer;
  }

  /// the marked methods by their names: bit 0 Probe.Leave is the method Leave, bit 1 it
  ///  takes two names, bit 2 Probe.Number takes a number and not two names, bit 3 a name
  ///  nothing is marked with finds nothing, bit 4 every marked method is listed
  public static int Found()
  {
    int answer = 0;
    Callback? leave = Callbacks.Find("Probe.Leave");
    if (leave != null && leave.Method.Name == "Leave") { answer |= 1; }
    if (leave != null && leave.Takes(typeof(string), typeof(string)) && !leave.Takes()) { answer |= 2; }
    Callback? number = Callbacks.Find("Probe.Number");
    if (number != null && number.Takes(typeof(int)) && !number.Takes(typeof(string), typeof(string))) { answer |= 4; }
    if (Callbacks.Find("Probe.Nothing") == null) { answer |= 8; }
    int listed = 0;
    foreach (Callback callback in Callbacks.All())
    {
      if (callback.Name == "Probe.Leave" || callback.Name == "Probe.Plain" || callback.Name == "Probe.Number" || callback.Name == "Math.Square") { listed++; }
    }
    if (listed == 4) { answer |= 16; }
    return answer;
  }
}
