using System;
using System.Collections.Generic;

#nullable enable
namespace OtherCsBindings
{
  /// a script type by its full name. more than one loaded assembly may have a type of a
  ///  name: the one meant is the engine's to say, by the project's answer for the name or
  ///  else by its rule, so that a name is one type on both sides
  public static class ScriptTypes
  {
    [NativeFunction("ScriptTypeChosen", false)] // bound by the host before entry
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, Int32*, Int32> NativeChosen;

    [NativeFunction("ScriptTypeStamp", false)] // bound by the host before entry
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64> NativeStamp;

    /// what each name asked for was found as, while the engine's stamp is the one it was
    ///  found at. emptied before an assembly unloads: a type held here would keep it loaded
    private static readonly Dictionary<string, Type?> found = new();
    private static ulong found_at = ulong.MaxValue;

    /// another number whenever a name may mean another type than it did: a type came or
    ///  went, or the project's answer for a name did. 0 before the host has bound it
    public static ulong Stamp
    {
      get
      {
        unsafe
        {
          return NativeStamp != null ? NativeStamp() : 0;
        }
      }
    }

    /// the type of that full name among the script assemblies' types; null when none has it
    public static Type? Find(string? full_name)
    {
      if (string.IsNullOrEmpty(full_name))
      {
        return null;
      }

      unsafe
      {
        if (NativeChosen == null || NativeStamp == null)
        {
          /// before the host has bound them there is nothing to choose between
          return TypeInterface.cached_types.FirstOrDefault(t => t.FullName == full_name);
        }

        ulong stamp = NativeStamp();
        if (stamp != found_at)
        {
          found.Clear();
          found_at = stamp;
        }
        if (found.TryGetValue(full_name, out Type? known))
        {
          return known;
        }

        Type? type = null;
        Int32 id = 0;
        using var name = new Utf8Arg(full_name, stackalloc byte[Utf8Arg.StackSize]);
        if (NativeChosen(name.Pointer, &id) != 0)
        {
          TypeInterface.cached_types.TryGet(id, out type);
        }
        else
        {
          /// a type only this side keeps, as one a field is of: no assembly's to choose between
          type = TypeInterface.cached_types.FirstOrDefault(t => t.FullName == full_name);
        }
        found[full_name] = type;
        return type;
      }
    }

    internal static void Forget()
    {
      found.Clear();
      found_at = ulong.MaxValue;
    }
  }
}
#nullable disable
