using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using OtherCsBindings;

namespace Other.Core
{
  /// one value as it crosses to the engine and comes from it: what an event carries and
  ///  what a message to an object's scripts is sent with. a number, a text, a vector, a
  ///  quaternion, an object, or a struct of such fields, which crosses as values by name
  internal static unsafe class ScriptValues
  {
    /// script_values::kind in otherlib/src/scripting/script_values.hpp is the same list in
    ///  the same order
    internal enum Kind : int
    {
      None = 0,
      Bool = 1,
      Int32 = 2,
      UInt32 = 3,
      Int64 = 4,
      UInt64 = 5,
      Float = 6,
      Double = 7,
      Text = 8,
      Vec2 = 9,
      Vec3 = 10,
      Vec4 = 11,
      Quat = 12,
      Named = 13,
      Object = 14,
      Asset = 15,
    }

    /// script_values::named_record on the native side, field for field
    [StructLayout(LayoutKind.Sequential)]
    internal struct Named
    {
      public byte* name;
      public byte* text;
      public long integer;
      public double number;
      public fixed float parts[4];
      public int what;
      public int text_length;
    }

    /// a struct's fields as they cross, found once for a type
    private sealed class Shape
    {
      public FieldInfo[] fields = Array.Empty<FieldInfo>();
      public Kind[] kinds = Array.Empty<Kind>();
      /// each field's name in UTF-8, ended with a zero
      public byte[][] names = Array.Empty<byte[]>();
      public object?[] values = Array.Empty<object?>();
      /// a value of another kind than the field is said once for the field
      public bool[] said = Array.Empty<bool>();
      /// why the type is no struct of named values. null when it is one
      public string? refused;
    }

    private static readonly Dictionary<Type, Shape> shapes = new();
    private static bool watching_unloads;
    /// what a value is packed into. the engine copies what it keeps before it calls
    ///  anything, so one buffer does for every value
    private static byte* scratch;
    private static int scratch_size;

    private static byte* Room(int size)
    {
      if (size > scratch_size)
      {
        int wanted = Math.Max(size, Math.Max(256, scratch_size * 2));
        scratch = (byte*)NativeMemory.Realloc(scratch, (nuint)wanted);
        scratch_size = wanted;
      }
      return scratch;
    }

    /// the value as the engine takes it: its kind, where its bytes are and how many. the
    ///  bytes hold until the next value is packed. throws for a type no value is made of
    internal static void Pack<T>(T value, out Kind kind, out void* data, out int count)
    {
      count = 1;
      if (value is null)
      {
        kind = Kind.None;
        data = null;
        count = 0;
        return;
      }

      switch (value)
      {
        case bool v: kind = Kind.Bool; data = Room(sizeof(uint)); *(uint*)data = v ? 1u : 0u; return;
        case int v: kind = Kind.Int32; data = Room(sizeof(int)); *(int*)data = v; return;
        case uint v: kind = Kind.UInt32; data = Room(sizeof(uint)); *(uint*)data = v; return;
        case long v: kind = Kind.Int64; data = Room(sizeof(long)); *(long*)data = v; return;
        case ulong v: kind = Kind.UInt64; data = Room(sizeof(ulong)); *(ulong*)data = v; return;
        case float v: kind = Kind.Float; data = Room(sizeof(float)); *(float*)data = v; return;
        case double v: kind = Kind.Double; data = Room(sizeof(double)); *(double*)data = v; return;
        case Vec2 v: kind = Kind.Vec2; data = Room(sizeof(Vec2)); *(Vec2*)data = v; count = 2; return;
        case Vec3 v: kind = Kind.Vec3; data = Room(sizeof(Vec3)); *(Vec3*)data = v; count = 3; return;
        case Vec4 v: kind = Kind.Vec4; data = Room(sizeof(Vec4)); *(Vec4*)data = v; count = 4; return;
        case Quaternion v: kind = Kind.Quat; data = Room(sizeof(Quaternion)); *(Quaternion*)data = v; count = 4; return;
        /// alone, an object and an asset are their ids
        case SceneObject v: kind = Kind.UInt64; data = Room(sizeof(ulong)); *(ulong*)data = v.ObjectID; return;
        case AssetHold v: kind = Kind.UInt64; data = Room(sizeof(ulong)); *(ulong*)data = v.Id; return;

        case string v:
          {
            int length = Encoding.UTF8.GetByteCount(v);
            byte* bytes = Room(length + 1);
            Encoding.UTF8.GetBytes(v, new Span<byte>(bytes, length));
            bytes[length] = 0;
            kind = Kind.Text;
            data = bytes;
            count = length;
          }
          return;

        default:
          break;
      }

      Shape shape = ShapeOf(typeof(T));
      if (shape.refused != null)
      {
        throw new NotSupportedException(shape.refused);
      }
      kind = Kind.Named;
      PackNamed(shape, value, out data, out count);
    }

    /// what the engine handed over, as the type that was asked for. false when that type
    ///  cannot take it. an integer is given to any integer type it fits in, to a float and
    ///  a double, and to a SceneObject as the object of that id
    internal static bool Read(Kind kind, IntPtr data, int count, Type wanted, out object? read)
    {
      read = null;
      switch (kind)
      {
        case Kind.Bool:
          if (wanted == typeof(bool)) { read = *(uint*)data != 0; }
          break;

        case Kind.Int32:
        case Kind.Int64:
        case Kind.UInt32:
        case Kind.UInt64:
          {
            bool negative = false;
            ulong magnitude;
            if (kind == Kind.Int32 || kind == Kind.Int64)
            {
              long signed = kind == Kind.Int32 ? *(int*)data : *(long*)data;
              negative = signed < 0;
              magnitude = negative ? (ulong)(-(signed + 1)) + 1 : (ulong)signed;
            }
            else
            {
              magnitude = kind == Kind.UInt32 ? *(uint*)data : *(ulong*)data;
            }
            read = Whole(negative, magnitude, wanted);
          }
          break;

        case Kind.Float:
          if (wanted == typeof(float)) { read = *(float*)data; }
          else if (wanted == typeof(double)) { read = (double)*(float*)data; }
          break;

        case Kind.Double:
          if (wanted == typeof(double)) { read = *(double*)data; }
          else if (wanted == typeof(float)) { read = (float)*(double*)data; }
          break;

        case Kind.Text:
          if (wanted == typeof(string)) { read = data == IntPtr.Zero ? string.Empty : Marshal.PtrToStringUTF8(data, count); }
          break;

        case Kind.Vec2:
          if (wanted == typeof(Vec2)) { read = *(Vec2*)data; }
          break;

        case Kind.Vec3:
          if (wanted == typeof(Vec3)) { read = *(Vec3*)data; }
          break;

        case Kind.Vec4:
          if (wanted == typeof(Vec4)) { read = *(Vec4*)data; }
          break;

        case Kind.Quat:
          if (wanted == typeof(Quaternion)) { read = *(Quaternion*)data; }
          break;

        case Kind.Named:
          if (IsStruct(wanted))
          {
            Shape shape = ShapeOf(wanted);
            if (shape.refused == null)
            {
              read = ReadNamed(shape, wanted, (Named*)data, count);
            }
          }
          break;

        default:
          break;
      }
      return read != null;
    }

    /// null when the type is one a value can be read as, and why not when it is not
    internal static string? WhyNot(Type type)
    {
      if (type == typeof(bool) || type == typeof(int) || type == typeof(uint) || type == typeof(long) || type == typeof(ulong) || type == typeof(float) || type == typeof(double) ||
          type == typeof(string) || type == typeof(Vec2) || type == typeof(Vec3) || type == typeof(Vec4) || type == typeof(Quaternion) || type == typeof(SceneObject))
      {
        return null;
      }
      return ShapeOf(type).refused;
    }

    private static bool IsStruct(Type type)
    {
      return type.IsValueType && !type.IsPrimitive && !type.IsEnum;
    }

    /// one whole number as the type asked for, when it fits there. null when it does not
    private static object? Whole(bool negative, ulong magnitude, Type wanted)
    {
      if (wanted == typeof(ulong))
      {
        return negative ? null : magnitude;
      }
      if (wanted == typeof(uint))
      {
        return !negative && magnitude <= uint.MaxValue ? (uint)magnitude : null;
      }
      if (wanted == typeof(long))
      {
        if (!negative)
        {
          return magnitude <= long.MaxValue ? (long)magnitude : null;
        }
        return magnitude <= (ulong)long.MaxValue + 1 ? unchecked(-(long)(magnitude - 1) - 1) : null;
      }
      if (wanted == typeof(int))
      {
        if (!negative)
        {
          return magnitude <= int.MaxValue ? (int)magnitude : null;
        }
        return magnitude <= (ulong)int.MaxValue + 1 ? unchecked(-(int)(magnitude - 1) - 1) : null;
      }
      if (wanted == typeof(double))
      {
        return negative ? -(double)magnitude : (double)magnitude;
      }
      if (wanted == typeof(float))
      {
        return negative ? -(float)magnitude : (float)magnitude;
      }
      /// an id is 64 bits with no sign, and a language that has only signed numbers
      ///  hands the same bits over as a number below zero
      if (wanted == typeof(SceneObject))
      {
        return SceneObject.FromId(negative ? unchecked(0ul - magnitude) : magnitude);
      }
      return null;
    }

    /// what a field of that type crosses as. None for a type a struct of named values
    ///  cannot hold
    private static Kind NamedKind(Type type)
    {
      if (type == typeof(bool)) { return Kind.Bool; }
      if (type == typeof(int) || type == typeof(uint) || type == typeof(long) || type == typeof(ulong)) { return Kind.Int64; }
      if (type == typeof(float) || type == typeof(double)) { return Kind.Double; }
      if (type == typeof(string)) { return Kind.Text; }
      if (type == typeof(Vec2)) { return Kind.Vec2; }
      if (type == typeof(Vec3)) { return Kind.Vec3; }
      if (type == typeof(Vec4)) { return Kind.Vec4; }
      if (type == typeof(Quaternion)) { return Kind.Quat; }
      if (type == typeof(SceneObject)) { return Kind.Object; }
      if (type == typeof(AssetHold)) { return Kind.Asset; }
      return Kind.None;
    }

    private static Shape ShapeOf(Type type)
    {
      if (shapes.TryGetValue(type, out Shape? known))
      {
        return known;
      }
      if (!watching_unloads)
      {
        ScriptAssemblies.Unloading += Forget;
        watching_unloads = true;
      }

      const string holds = "bool, an integer, float, double, string, Vec2 to Vec4, Quaternion, SceneObject or AssetHold";
      var shape = new Shape();
      if (!IsStruct(type))
      {
        shape.refused = $"A {type.Name} is no value an event or a message carries: use {holds}, or a struct with public fields of those.";
      }
      else
      {
        FieldInfo[] fields = type.GetFields(BindingFlags.Instance | BindingFlags.Public);
        if (fields.Length == 0)
        {
          shape.refused = $"The struct {type.Name} has no public fields, so there is nothing of it to carry.";
        }
        shape.fields = fields;
        shape.kinds = new Kind[fields.Length];
        shape.names = new byte[fields.Length][];
        shape.values = new object?[fields.Length];
        shape.said = new bool[fields.Length];
        for (int i = 0; i < fields.Length; i++)
        {
          shape.kinds[i] = NamedKind(fields[i].FieldType);
          shape.names[i] = Encoding.UTF8.GetBytes(fields[i].Name + '\0');
          if (shape.kinds[i] == Kind.None)
          {
            shape.refused = $"The field '{fields[i].Name}' of the struct {type.Name} is a {fields[i].FieldType.Name}, which is not carried: a field is {holds}, and not another struct.";
          }
        }
      }

      shapes[type] = shape;
      return shape;
    }

    /// a struct's type is code of the assembly it was written in
    private static void Forget(Assembly assembly)
    {
      var gone = new List<Type>();
      foreach (Type type in shapes.Keys)
      {
        if (type.Assembly == assembly)
        {
          gone.Add(type);
        }
      }
      foreach (Type type in gone)
      {
        shapes.Remove(type);
      }

      if (assembly == typeof(ScriptValues).Assembly)
      {
        ScriptAssemblies.Unloading -= Forget;
        watching_unloads = false;
        NativeMemory.Free(scratch);
        scratch = null;
        scratch_size = 0;
      }
    }

    /// the records first, then every name and every text: the room is taken once, since
    ///  taking more would move what was already written
    private static void PackNamed(Shape shape, object boxed, out void* data, out int count)
    {
      int fields = shape.fields.Length;
      int size = fields * sizeof(Named);
      for (int i = 0; i < fields; i++)
      {
        shape.values[i] = shape.fields[i].GetValue(boxed);
        size += shape.names[i].Length;
        if (shape.values[i] is string text)
        {
          size += Encoding.UTF8.GetByteCount(text);
        }
      }

      byte* room = Room(size);
      Named* records = (Named*)room;
      byte* at = room + fields * sizeof(Named);
      for (int i = 0; i < fields; i++)
      {
        Named* record = records + i;
        *record = default;
        record->what = (int)shape.kinds[i];
        record->name = at;
        shape.names[i].CopyTo(new Span<byte>(at, shape.names[i].Length));
        at += shape.names[i].Length;

        switch (shape.values[i])
        {
          case bool v: record->integer = v ? 1 : 0; break;
          case int v: record->integer = v; break;
          case uint v: record->integer = v; break;
          case long v: record->integer = v; break;
          case ulong v: record->integer = unchecked((long)v); break;
          case float v: record->number = v; break;
          case double v: record->number = v; break;
          case Vec2 v: record->parts[0] = v.X; record->parts[1] = v.Y; break;
          case Vec3 v: record->parts[0] = v.X; record->parts[1] = v.Y; record->parts[2] = v.Z; break;
          case Vec4 v: record->parts[0] = v.X; record->parts[1] = v.Y; record->parts[2] = v.Z; record->parts[3] = v.W; break;
          case Quaternion v: record->parts[0] = v.X; record->parts[1] = v.Y; record->parts[2] = v.Z; record->parts[3] = v.W; break;
          case SceneObject v: record->integer = unchecked((long)v.ObjectID); break;
          case AssetHold v: record->integer = unchecked((long)v.Id); break;

          case string v:
            {
              int length = Encoding.UTF8.GetByteCount(v);
              Encoding.UTF8.GetBytes(v, new Span<byte>(at, length));
              record->text = at;
              record->text_length = length;
              at += length;
            }
            break;

          /// a text, an object or an asset that is null: an empty text, and the id 0
          default:
            break;
        }
        shape.values[i] = null;
      }

      data = room;
      count = fields;
    }

    /// a field the list has no value for keeps what a new struct has, and so does one the
    ///  list has a value of another kind for, which is said once for the field
    private static object ReadNamed(Shape shape, Type type, Named* records, int count)
    {
      object boxed = Activator.CreateInstance(type)!;
      for (int r = 0; records != null && r < count; r++)
      {
        Named* record = records + r;
        int field = FieldNamed(shape, record->name);
        if (field < 0)
        {
          continue;
        }

        object? value = Fit(record, shape.fields[field].FieldType);
        if (value != null)
        {
          shape.fields[field].SetValue(boxed, value);
        }
        else if (!shape.said[field] && !Empty(record, shape.fields[field].FieldType))
        {
          shape.said[field] = true;
          Logger.LogError($"The field '{shape.fields[field].Name}' of {type.Name} was left as it was: the value sent under that name is a {(Kind)record->what}, which a {shape.fields[field].FieldType.Name} cannot take.");
        }
      }
      return boxed;
    }

    /// an object that is none is a null SceneObject, which is no mistake of the sender's
    private static bool Empty(Named* record, Type wanted)
    {
      return wanted == typeof(SceneObject) && ((Kind)record->what == Kind.Object || (Kind)record->what == Kind.Int64) && record->integer == 0;
    }

    private static int FieldNamed(Shape shape, byte* name)
    {
      if (name == null)
      {
        return -1;
      }
      for (int i = 0; i < shape.names.Length; i++)
      {
        byte[] own = shape.names[i];
        int at = 0;
        while (at < own.Length && name[at] == own[at] && own[at] != 0)
        {
          at++;
        }
        if (at < own.Length && own[at] == 0 && name[at] == 0)
        {
          return i;
        }
      }
      return -1;
    }

    /// one named value as a field of that type. null when the field cannot take it
    private static object? Fit(Named* record, Type wanted)
    {
      switch ((Kind)record->what)
      {
        case Kind.Bool:
          return wanted == typeof(bool) ? record->integer != 0 : null;

        case Kind.Int64:
        case Kind.Object:
        case Kind.Asset:
          {
            /// an asset is taken as its id: what holds one is made by loading it
            if (wanted == typeof(AssetHold) || ((Kind)record->what != Kind.Int64 && (wanted == typeof(float) || wanted == typeof(double))))
            {
              return null;
            }
            if ((Kind)record->what != Kind.Int64)
            {
              return Whole(false, unchecked((ulong)record->integer), wanted);
            }
            long signed = record->integer;
            bool negative = signed < 0;
            return Whole(negative, negative ? (ulong)(-(signed + 1)) + 1 : (ulong)signed, wanted);
          }

        case Kind.Double:
          if (wanted == typeof(double)) { return record->number; }
          return wanted == typeof(float) ? (float)record->number : null;

        case Kind.Text:
          if (wanted != typeof(string)) { return null; }
          return record->text == null ? string.Empty : Marshal.PtrToStringUTF8((IntPtr)record->text, record->text_length);

        case Kind.Vec2:
          return wanted == typeof(Vec2) ? new Vec2(record->parts[0], record->parts[1]) : null;

        case Kind.Vec3:
          return wanted == typeof(Vec3) ? new Vec3(record->parts[0], record->parts[1], record->parts[2]) : null;

        case Kind.Vec4:
          return wanted == typeof(Vec4) ? new Vec4(record->parts[0], record->parts[1], record->parts[2], record->parts[3]) : null;

        case Kind.Quat:
          return wanted == typeof(Quaternion) ? new Quaternion(record->parts[0], record->parts[1], record->parts[2], record->parts[3]) : null;

        default:
          return null;
      }
    }
  }
}
