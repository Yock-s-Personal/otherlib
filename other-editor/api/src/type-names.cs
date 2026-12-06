using System;
using OtherCsBindings;

namespace Other.Editor
{
  /// whose a loaded script assembly is
  public enum AssemblyOwner
  {
    Project = 0,
    /// the editor loaded it for its own use
    Editor,
    Engine,
  }

  /// one of the assemblies that have a type of a name
  public readonly struct TypeNameHolder
  {
    public readonly string Assembly;
    public readonly AssemblyOwner Owner;

    internal TypeNameHolder(string assembly, AssemblyOwner owner)
    {
      Assembly = assembly;
      Owner = owner;
    }

    /// as a person is told it: "Game (the project's)"
    public string Label
    {
      get
      {
        switch (Owner)
        {
          case AssemblyOwner.Editor: return $"{Assembly} (the editor's)";
          case AssemblyOwner.Engine: return $"{Assembly} (the engine's)";
          default: return $"{Assembly} (the project's)";
        }
      }
    }
  }

  /// a type name that more than one loaded script assembly has
  public sealed class SharedTypeName
  {
    /// the type's full name
    public string Name { get; internal set; } = "";
    /// the kind of script type it is, as "behavior"
    public string Kind { get; internal set; } = "";
    /// the assembly the project's answer names, when it is one of the holders; else empty
    public string Answer { get; internal set; } = "";
    /// the assemblies that have it. the first is the one meant when there is no answer
    public TypeNameHolder[] Holders { get; internal set; } = Array.Empty<TypeNameHolder>();
  }

  /// the type names that more than one script assembly has, and the answers a project
  ///  keeps for them: which assembly's type a name means. an answer is in the project
  ///  file, so a packaged game means the same types
  public static unsafe class TypeNames
  {
    [NativeFunction("EditorTypeNamesStamp")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativeStamp;
    [NativeFunction("EditorTypeNamesShared")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeShared;
    [NativeFunction("EditorTypeNamesKept")]
    internal static delegate* unmanaged[Cdecl]<byte*> NativeKept;
    [NativeFunction("EditorTypeNamesChoose")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*> NativeChoose;

    /// another number whenever a script type comes or goes, or an answer does
    public static ulong Stamp => NativeStamp();

    /// the names of a kind that is asked about which more than one assembly has, by name
    public static SharedTypeName[] Shared()
    {
      string text = Utf8Arg.Read(NativeShared());
      if (text.Length == 0)
      {
        return Array.Empty<SharedTypeName>();
      }

      string[] lines = text.Split('\n');
      var shared = new SharedTypeName[lines.Length];
      for (int i = 0; i < lines.Length; i++)
      {
        string[] cells = lines[i].Split('\t');
        var holders = new TypeNameHolder[Math.Max((cells.Length - 3) / 2, 0)];
        for (int h = 0; h < holders.Length; h++)
        {
          int.TryParse(cells[4 + h * 2], out int owner);
          holders[h] = new TypeNameHolder(cells[3 + h * 2], (AssemblyOwner)owner);
        }
        shared[i] = new SharedTypeName
        {
          Name = cells[0],
          Kind = cells.Length > 1 ? cells[1] : "",
          Answer = cells.Length > 2 ? cells[2] : "",
          Holders = holders,
        };
      }
      return shared;
    }

    /// the answers the project file has, as a name and the assembly it names, by name. one
    ///  may name an assembly that is not loaded, or a name only one assembly has now
    public static (string Name, string Assembly)[] Kept()
    {
      string text = Utf8Arg.Read(NativeKept());
      if (text.Length == 0)
      {
        return Array.Empty<(string, string)>();
      }

      string[] lines = text.Split('\n');
      var kept = new (string, string)[lines.Length];
      for (int i = 0; i < lines.Length; i++)
      {
        string[] cells = lines[i].Split('\t');
        kept[i] = (cells[0], cells.Length > 1 ? cells[1] : "");
      }
      return kept;
    }

    /// writes into the project file that a name means the type in that assembly, which
    ///  it does from then on: behaviors of the name on loaded objects are made again
    ///  from it. empty when it was done; otherwise why it was not
    public static string Choose(string name, string assembly)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      using var assembly_utf8 = new Utf8Arg(assembly, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeChoose(name_utf8.Pointer, assembly_utf8.Pointer));
    }

    /// takes a name's answer out of the project file: the name means what the engine's
    ///  rule says again. empty when it was done; otherwise why it was not
    public static string Forget(string name)
    {
      return Choose(name, "");
    }
  }
}
