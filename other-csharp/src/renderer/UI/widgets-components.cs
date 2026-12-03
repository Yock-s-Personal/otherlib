using Other.Core;
using OtherCsBindings;
using System;
using System.Collections.Generic;

namespace Other.UI
{
  /// the rows of a component the engine has: what its fields are and what they hold is
  ///  asked of the engine in the form a behaviour's are, and they are drawn by the same
  ///  rows (DrawFields). nothing here knows one kind of component from another
  public static partial class Widgets
  {
    [NativeFunction("ComponentDescribe")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, int, int> NativeComponentDescribe;
    [NativeFunction("ComponentCapture")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, byte*, int, int> NativeComponentCapture;
    [NativeFunction("ComponentApply")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, byte*, int, NativeBool32> NativeComponentApply;

    /// how many objects are looked at to mark a field they do not all hold the same in
    public const int kMostCompared = 32;
    /// how far a number of a component goes for each pixel it is dragged
    private const float kComponentSpeed = 0.01f;

    /// what a kind of component's fields are, by its id. kept: the engine's kinds do not change
    private static readonly Dictionary<ulong, FieldDescription[]?> component_descriptions = new();
    private static readonly List<SceneObject> one_object = new();
    private static byte[] other_values = new byte[1024];
    private static bool[] mixed_fields = new bool[32];
    private static readonly FieldWriter other_edit = new();

    /// the rows of the object's component of that kind. true when one was changed, which
    ///  the component has by the time this returns. an object's scripts have no rows
    ///  here: Behaviors draws them
    public static bool ComponentFields(SceneObject item, ComponentType type)
    {
      one_object.Clear();
      one_object.Add(item);
      bool changed = ComponentFields(one_object, type);
      one_object.Clear();
      return changed;
    }

    /// the same for several objects that each have one: the rows show what the first
    ///  holds, a field the others do not all hold the same in is marked, and what is
    ///  changed is changed in every one
    public static bool ComponentFields(IReadOnlyList<SceneObject> items, ComponentType type)
    {
      if (type == null || items.Count == 0 || items[0] == null || !items[0].IsAlive)
      {
        return false;
      }
      text_muted = Theme.Color("core.text_muted");
      text_disabled = Theme.Color("core.text_disabled");

      FieldDescription[]? described = DescribedComponent(type);
      if (described == null)
      {
        PropertyDisplay("Status", "what its fields are could not be read", text_disabled);
        return false;
      }

      int size = CaptureComponent(items[0].ObjectID, type.Id, ref field_values);
      if (size <= 0)
      {
        return false;
      }
      ReadOnlySpan<byte> values = field_values.AsSpan(0, size);
      bool[]? mixed = items.Count > 1 ? MixedFields(items, type, described, values) : null;

      /// what is changed is written as a stream of its own, of only the fields that changed
      field_edit.Clear();
      int count_at = field_edit.Reserve32();
      uint count = 0;
      field_speed = kComponentSpeed;
      DrawFields(described, values, mixed, ref count);
      field_speed = 0.1f;
      if (count == 0)
      {
        return false;
      }

      field_edit.Patch32(count_at, count);
      bool changed = ApplyComponent(items[0].ObjectID, type.Id, field_edit);
      for (int i = 1; i < items.Count; i++)
      {
        if (items[i] == null || !items[i].IsAlive)
        {
          continue;
        }
        /// each of the others keeps the parts of a vector that were not the ones changed
        int had = CaptureComponent(items[i].ObjectID, type.Id, ref other_values);
        EditForOther(field_edit.Written, values, other_values.AsSpan(0, Math.Max(had, 0)));
        changed |= ApplyComponent(items[i].ObjectID, type.Id, other_edit);
      }
      return changed;
    }

    private static unsafe bool ApplyComponent(ulong object_id, ulong component_id, FieldWriter given)
    {
      fixed (byte* bytes = given.Written)
      {
        return NativeComponentApply(object_id, component_id, bytes, given.Length);
      }
    }

    /// the edit as another of the objects is to take it, in other_edit: a field is given
    ///  whole, but for a vector, of which only the numbers that are not what the first
    ///  object had are given and the rest are the other's own. so two objects that are
    ///  moved along one axis stay where they were along the others
    private static void EditForOther(ReadOnlySpan<byte> given, ReadOnlySpan<byte> first, ReadOnlySpan<byte> other)
    {
      other_edit.Clear();
      int count_at = other_edit.Reserve32();
      uint count = 0;
      var reader = new FieldReader(given);
      while (reader.Next(out FieldEntry field))
      {
        other_edit.U16((ushort)field.Name.Length);
        other_edit.Bytes(field.Name);
        other_edit.U8((byte)field.Kind);
        int size_at = other_edit.Reserve32();
        bool vector = field.Kind == FieldKind.Vec2 || field.Kind == FieldKind.Vec3 || field.Kind == FieldKind.Vec4;
        if (vector && FieldReader.Find(first, field.Name, out FieldEntry was) && FieldReader.Find(other, field.Name, out FieldEntry theirs)
            && was.Body.Length == field.Body.Length && theirs.Body.Length == field.Body.Length)
        {
          for (int at = 0; at + 4 <= field.Body.Length; at += 4)
          {
            bool same = field.Body.Slice(at, 4).SequenceEqual(was.Body.Slice(at, 4));
            other_edit.Bytes((same ? theirs.Body : field.Body).Slice(at, 4));
          }
        }
        else
        {
          other_edit.Bytes(field.Body);
        }
        other_edit.Patch32(size_at, (uint)(other_edit.Length - size_at - 4));
        count++;
      }
      other_edit.Patch32(count_at, count);
    }

    private static unsafe int CaptureComponent(ulong object_id, ulong component_id, ref byte[] into)
    {
      int size;
      fixed (byte* values = into)
      {
        size = NativeComponentCapture(object_id, component_id, values, into.Length);
      }
      if (size > into.Length)
      {
        into = new byte[size * 2];
        fixed (byte* values = into)
        {
          size = NativeComponentCapture(object_id, component_id, values, into.Length);
        }
      }
      return size <= into.Length ? size : 0;
    }

    private static unsafe FieldDescription[]? DescribedComponent(ComponentType type)
    {
      if (component_descriptions.TryGetValue(type.Id, out FieldDescription[]? known))
      {
        return known;
      }

      byte[] stream = new byte[4096];
      int size;
      fixed (byte* bytes = stream)
      {
        size = NativeComponentDescribe(type.Id, bytes, stream.Length);
      }
      if (size > stream.Length)
      {
        stream = new byte[size];
        fixed (byte* bytes = stream)
        {
          size = NativeComponentDescribe(type.Id, bytes, stream.Length);
        }
      }

      FieldDescription[]? described = size > 0 && size <= stream.Length ? FieldDescription.Read(stream.AsSpan(0, size)) : null;
      if (described == null)
      {
        Core.Logger.LogError($"What the fields of the component '{type.Name}' are could not be read: its rows are not drawn.");
      }
      component_descriptions[type.Id] = described;
      return described;
    }

    /// which fields the objects do not all hold the same in, by where each is in described
    private static bool[] MixedFields(IReadOnlyList<SceneObject> items, ComponentType type, FieldDescription[] described, ReadOnlySpan<byte> first)
    {
      if (mixed_fields.Length < described.Length)
      {
        mixed_fields = new bool[described.Length];
      }
      Array.Clear(mixed_fields, 0, mixed_fields.Length);

      int compared = Math.Min(items.Count, kMostCompared);
      for (int i = 1; i < compared; i++)
      {
        if (items[i] == null || !items[i].IsAlive)
        {
          continue;
        }
        int size = CaptureComponent(items[i].ObjectID, type.Id, ref other_values);
        if (size <= 0)
        {
          continue;
        }
        ReadOnlySpan<byte> other = other_values.AsSpan(0, size);
        for (int f = 0; f < described.Length; f++)
        {
          if (mixed_fields[f] || !FieldReader.Find(first, described[f].NameUtf8, out FieldEntry mine))
          {
            continue;
          }
          mixed_fields[f] = !FieldReader.Find(other, described[f].NameUtf8, out FieldEntry theirs) || !mine.Body.SequenceEqual(theirs.Body);
        }
      }
      return mixed_fields;
    }
  }
}
