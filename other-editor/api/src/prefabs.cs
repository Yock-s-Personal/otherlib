using System;
using OtherCsBindings;

namespace Other.Editor
{
  /// what an object is to a prefab
  public enum PrefabPart
  {
    /// it was made from no prefab
    None = 0,
    /// it was made from a prefab's top, and names the prefab
    Top,
    /// it was made from an object under a prefab's top
    Part,
  }

  /// one thing an object of an instance has that the prefab's object does not
  public readonly struct PrefabDifference
  {
    public readonly ulong Object;
    /// the component, by the name the editor shows it by. empty for the object's own
    ///  name, tags or whether it is shown, which Field then says
    public readonly string Component;
    /// the field: one of a struct inside as "settings.mass", a behavior's as
    ///  "Mover.speed". empty for the whole of a component
    public readonly string Field;
    /// the prefab's object has no such component
    public readonly bool Added;

    internal PrefabDifference(ulong item, string component, string field, bool added)
    {
      Object = item;
      Component = component;
      Field = field;
      Added = added;
    }
  }

  /// an object and the prefab it was made from, as they were when this was asked for
  public sealed class PrefabState
  {
    public static readonly PrefabState None = new();

    public PrefabPart Part { get; internal set; }
    /// the object made from the prefab's top
    public SceneObject? Top { get; internal set; }
    /// the prefab, as the scene names it
    public string Prefab { get; internal set; } = "";
    public bool Readable { get; internal set; }
    /// it still has every object and component the prefab has, where the prefab has
    ///  them. one that does not is cut loose when its scene is saved
    public bool SameShape { get; internal set; } = true;
    /// what the whole instance has that its prefab does not. where its top is and how
    ///  it is turned are its own, and are not among these
    public PrefabDifference[] Differences { get; internal set; } = Array.Empty<PrefabDifference>();

    /// how many of them are an object's
    public int CountOn(ulong item)
    {
      int count = 0;
      for (int i = 0; i < Differences.Length; i++)
      {
        count += Differences[i].Object == item ? 1 : 0;
      }
      return count;
    }
  }

  /// prefabs as the editor works with them. a script lays one down with Scene.Instantiate
  public static unsafe class Prefabs
  {
    [NativeFunction("EditorPrefabState")]
    internal static delegate* unmanaged[Cdecl]<ulong, ulong*, uint*, byte*> NativeState;
    [NativeFunction("EditorPrefabMake")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, NativeBool32*, byte*> NativeMake;
    [NativeFunction("EditorPrefabPlace")]
    internal static delegate* unmanaged[Cdecl]<byte*, ulong, ulong> NativePlace;
    [NativeFunction("EditorPrefabPutBack")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*, byte*> NativePutBack;
    [NativeFunction("EditorPrefabWrite")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*, byte*> NativeWrite;
    [NativeFunction("EditorPrefabCutLoose")]
    internal static delegate* unmanaged[Cdecl]<ulong, void> NativeCutLoose;

    /// what an object is to a prefab, and what its instance has that the prefab does
    ///  not. this compares the whole instance: ask a few times a second, not every frame
    public static PrefabState Of(SceneObject? item)
    {
      if (item == null || !item.IsAlive)
      {
        return PrefabState.None;
      }
      ulong top = 0;
      uint flags = 0;
      string text = Utf8Arg.Read(NativeState(item.ObjectID, &top, &flags));
      PrefabPart part = (PrefabPart)(flags & 3u);
      if (part == PrefabPart.None)
      {
        return PrefabState.None;
      }

      string[] lines = text.Split('\n');
      var differences = new PrefabDifference[Math.Max(lines.Length - 1, 0)];
      for (int i = 1; i < lines.Length; i++)
      {
        string[] cells = lines[i].Split('\t');
        differences[i - 1] = cells.Length == 4 && ulong.TryParse(cells[0], out ulong id)
          ? new PrefabDifference(id, cells[1], cells[2], cells[3] == "1")
          : new PrefabDifference(0, "", "", false);
      }
      return new PrefabState
      {
        Part = part,
        Top = SceneObject.FromId(top),
        Prefab = lines[0],
        Readable = (flags & (1u << 2)) != 0,
        SameShape = (flags & (1u << 3)) != 0,
        Differences = differences,
      };
    }

    /// writes a prefab of an object and what is under it into a folder, named for the
    ///  object, which is an instance of it from then on. empty when it was made, with
    ///  the file it is; otherwise why it was not
    public static string Make(SceneObject item, string folder, out string file)
    {
      file = "";
      using var folder_utf8 = new Utf8Arg(folder, stackalloc byte[Utf8Arg.StackSize]);
      NativeBool32 made = false;
      string answer = Utf8Arg.Read(NativeMake(item.ObjectID, folder_utf8.Pointer, &made));
      if (!made)
      {
        return answer;
      }
      file = answer;
      return "";
    }

    /// lays a prefab down under an object, or at the top of the scene, as one undo step,
    ///  and selects it. null when the prefab cannot be read
    public static SceneObject? Place(string prefab, SceneObject? parent = null)
    {
      using var prefab_utf8 = new Utf8Arg(prefab, stackalloc byte[Utf8Arg.StackSize]);
      ulong made = NativePlace(prefab_utf8.Pointer, parent != null && parent.IsAlive ? parent.ObjectID : 0);
      return made != 0 ? SceneObject.FromId(made) : null;
    }

    /// gives an instance back what its prefab has, as one undo step: one field of one
    ///  component of the object, a whole component (no field), one of the object's own
    ///  (no component: "name", "visible", "tags"), or everything of the whole instance
    ///  (neither). empty when it was done, and otherwise why it was not.
    ///  the scene's objects are made again: an object held from before is not alive after
    public static string PutBack(SceneObject item, string component = "", string field = "")
    {
      using var component_utf8 = new Utf8Arg(component, stackalloc byte[Utf8Arg.StackSize]);
      using var field_utf8 = new Utf8Arg(field, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativePutBack(item.ObjectID, component_utf8.Pointer, field_utf8.Pointer));
    }

    /// the other way: the prefab's file is given what the instance has, said the same
    ///  way, and every instance in the open scene is made again from it, each keeping
    ///  what it differs in. this is not undone: a file was written
    public static string WriteIntoPrefab(SceneObject item, string component = "", string field = "")
    {
      using var component_utf8 = new Utf8Arg(component, stackalloc byte[Utf8Arg.StackSize]);
      using var field_utf8 = new Utf8Arg(field, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeWrite(item.ObjectID, component_utf8.Pointer, field_utf8.Pointer));
    }

    /// the instance an object is part of is plain objects from here on, as one undo step
    public static void CutLoose(SceneObject item)
    {
      NativeCutLoose(item.ObjectID);
    }
  }
}
