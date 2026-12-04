using System;
using System.Collections.Generic;
using System.Reflection;
using Other.Core;
using OtherCsBindings;

namespace Other
{
  /// one behaviour a project has, in whichever language it is written
  public readonly struct BehaviorName
  {
    /// what its language knows it by: a C# class's full name, a Lua behaviour's name
    public readonly string Name;
    public readonly bool Lua;
    /// both languages have a behaviour of this name
    public readonly bool InBoth;

    public BehaviorName(string name, bool lua, bool in_both)
    {
      Name = name;
      Lua = lua;
      InBoth = in_both;
    }

    public string Language => Lua ? "Lua" : "C#";
    /// what a scene's file writes for it: its name, with its language where both have it
    public string Written => InBoth ? (Lua ? BehaviorNames.kLuaPrefix : BehaviorNames.kCsPrefix) + Name : Name;
  }

  /// the behaviours a project has in C# and in Lua, by name: what a list offers to put on
  ///  an object. an object's own behaviours are asked of the object (Widgets.Behaviors
  ///  draws them)
  public static unsafe class BehaviorNames
  {
    public const string kLuaPrefix = "lua:";
    public const string kCsPrefix = "C#:";

    [NativeFunction("BehaviorAddNamed")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, NativeBool32> NativeAddNamed;
    [NativeFunction("BehaviorRemoveNamed")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, NativeBool32> NativeRemoveNamed;
    [NativeFunction("BehaviorLanguageAt")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, int> NativeLanguageAt;
    [NativeFunction("BehaviorNotes")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeNotes;
    [NativeFunction("BehaviorStamp")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativeStamp;
    [NativeFunction("LuaBehaviorCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeLuaCount;
    [NativeFunction("LuaBehaviorAt")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeLuaAt;
    [NativeFunction("BehaviorPlainUses")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativePlainUses;
    [NativeFunction("BehaviorWriteLanguage")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32, int> NativeWriteLanguage;

    private static readonly char[] kLines = { '\n' };

    /// another number each time the project's Lua behaviours may be other than they were:
    ///  its Lua was run again
    public static ulong LuaStamp => NativeStamp();

    /// every behaviour the project has: C#'s by name, then Lua's by name. made each time
    ///  it is asked for, which is when a list is opened and not each frame
    public static List<BehaviorName> All()
    {
      var cs = new List<string>();
      foreach (Assembly assembly in ScriptAssemblies.All)
      {
        if (assembly == typeof(OtherBehavior).Assembly)
        {
          continue;
        }
        Type[] types;
        try
        {
          types = assembly.GetTypes();
        }
        catch (ReflectionTypeLoadException partly)
        {
          types = Array.FindAll(partly.Types, type => type != null)!;
        }
        foreach (Type type in types)
        {
          if (type.IsClass && !type.IsAbstract && !type.IsNested && type.FullName != null && typeof(OtherBehavior).IsAssignableFrom(type) && !cs.Contains(type.FullName))
          {
            cs.Add(type.FullName);
          }
        }
      }
      cs.Sort(StringComparer.Ordinal);

      var lua = new List<string>();
      int count = NativeLuaCount();
      for (int i = 0; i < count; i++)
      {
        lua.Add(Utf8Arg.Read(NativeLuaAt(i)));
      }
      lua.Sort(StringComparer.Ordinal);

      var all = new List<BehaviorName>(cs.Count + lua.Count);
      foreach (string name in cs)
      {
        all.Add(new BehaviorName(name, false, lua.Contains(name)));
      }
      foreach (string name in lua)
      {
        all.Add(new BehaviorName(name, true, cs.Contains(name)));
      }
      return all;
    }

    /// the names both languages have a behaviour of
    public static List<string> InBothLanguages()
    {
      var both = new List<string>();
      foreach (BehaviorName name in All())
      {
        if (name.InBoth && !name.Lua)
        {
          both.Add(name.Name);
        }
      }
      return both;
    }

    /// puts a behaviour on an object by the name a scene's file has for it: "Spin",
    ///  "lua:Spin", "C#:Spin". false when the object is gone
    public static bool AddTo(SceneObject item, string written)
    {
      if (item == null || !item.IsAlive || string.IsNullOrEmpty(written))
      {
        return false;
      }
      using var name = new Utf8Arg(written, stackalloc byte[Utf8Arg.StackSize]);
      return NativeAddNamed(item.ObjectID, name.Pointer);
    }

    /// false when the object has no behaviour written so
    public static bool RemoveFrom(SceneObject item, string written)
    {
      if (item == null || !item.IsAlive || string.IsNullOrEmpty(written))
      {
        return false;
      }
      using var name = new Utf8Arg(written, stackalloc byte[Utf8Arg.StackSize]);
      return NativeRemoveNamed(item.ObjectID, name.Pointer);
    }

    /// whether the object's behaviour at that place is Lua's
    public static bool IsLuaAt(SceneObject item, int index)
    {
      return item != null && item.IsAlive && NativeLanguageAt(item.ObjectID, index) == 1;
    }

    /// what was said of a Lua behaviour's fields as its file was read, a line each
    public static string[] Notes(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeNotes(name_utf8.Pointer)).Split(kLines, StringSplitOptions.RemoveEmptyEntries);
    }

    /// the project's scenes and prefabs that name a behaviour without its language. it
    ///  reads those files: asked when the names change, not each frame
    public static string[] PlainUses(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativePlainUses(name_utf8.Pointer)).Split(kLines, StringSplitOptions.RemoveEmptyEntries);
    }

    /// writes the language into every file that names the behaviour without one, and
    ///  into the scenes that are loaded. how many files and loaded behaviours were changed
    public static int WriteLanguage(string name, bool lua)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return NativeWriteLanguage(name_utf8.Pointer, lua);
    }
  }
}
