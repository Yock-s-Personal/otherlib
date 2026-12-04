using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using Other.Core;

/// everything the scripting assembly gives a script, read from the assembly itself: its
///  public types and their public members, for the suite to hold against the list of what
///  a script can ask
public static class ApiListProbe
{
  /// the file the listing is written to, in the machine's folder for such things
  public const string kFileName = "other-script-api-csharp.txt";

  private static string NameOf(Type type)
  {
    string name = type.Name;
    int tick = name.IndexOf('`');
    if (tick >= 0)
    {
      name = name.Substring(0, tick);
    }
    return type.IsNested ? NameOf(type.DeclaringType!) + "." + name : name;
  }

  /// writes a line a type ("T Name") and a line a member ("M Type.Member"), sorted, and
  ///  gives how many lines. a member is one a script can write: a method, a property, a
  ///  field, an event; not a constructor, an operator or what the compiler makes
  public static int Write()
  {
    SortedSet<string> lines = new SortedSet<string>(StringComparer.Ordinal);
    const BindingFlags kOwn = BindingFlags.Public | BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly;
    foreach (Type type in typeof(Time).Assembly.GetExportedTypes())
    {
      string type_name = NameOf(type);
      lines.Add("T " + type_name);
      if (type.IsEnum || typeof(Delegate).IsAssignableFrom(type))
      {
        continue;
      }
      foreach (MemberInfo member in type.GetMembers(kOwn))
      {
        if (member is ConstructorInfo || member is Type)
        {
          continue;
        }
        if (member is MethodBase method && method.IsSpecialName)
        {
          continue;
        }
        lines.Add("M " + type_name + "." + member.Name);
      }
    }
    File.WriteAllLines(Path.Combine(Path.GetTempPath(), kFileName), lines);
    return lines.Count;
  }
}
