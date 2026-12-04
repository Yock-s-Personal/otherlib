using System;
using System.Globalization;
using System.Text;
using OtherCsBindings;

namespace Other
{
  /// what a game keeps from one run to the next: named stores of named values, and whole
  ///  files beside them. a name is letters, digits, '-', '_' and '.', never a path.
  ///  a project in work keeps them in its own .other/saved, a game in the user's
  ///  application data. what was changed is saved when the play or the game ends, and
  ///  when Save is called
  public static class Storage
  {
    [NativeFunction("StorageHas")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32> NativeHas;
    [NativeFunction("StorageGetInt")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, long, long> NativeGetInt;
    [NativeFunction("StorageSetInt")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, long, NativeBool32> NativeSetInt;
    [NativeFunction("StorageGetFloat")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, double, double> NativeGetFloat;
    [NativeFunction("StorageSetFloat")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, double, NativeBool32> NativeSetFloat;
    [NativeFunction("StorageGetBool")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, NativeBool32> NativeGetBool;
    [NativeFunction("StorageSetBool")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32, NativeBool32> NativeSetBool;
    [NativeFunction("StorageGetText")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, byte*, byte*> NativeGetText;
    [NativeFunction("StorageSetText")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, byte*, NativeBool32> NativeSetText;
    [NativeFunction("StorageGetVector")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, float*, int, void> NativeGetVector;
    [NativeFunction("StorageSetVector")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, float*, int, NativeBool32> NativeSetVector;
    [NativeFunction("StorageRemove")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, NativeBool32> NativeRemove;
    [NativeFunction("StorageClear")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeClear;
    [NativeFunction("StorageSave")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeSave;
    [NativeFunction("StorageSaveAll")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativeSaveAll;
    [NativeFunction("StorageReadFile")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, int, int> NativeReadFile;
    [NativeFunction("StorageWriteFile")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, int, NativeBool32> NativeWriteFile;
    [NativeFunction("StorageHasFile")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeHasFile;
    [NativeFunction("StorageDeleteFile")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeDeleteFile;
    [NativeFunction("StorageFolder")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*> NativeFolder;

    /// the store of that name. it is read from its file the first time it is asked
    ///  anything, and one with no file yet is empty
    public static Store Open(string name) => new Store(name);

    /// every store that was changed. false, with why in the log, when one was not saved
    public static bool SaveAll()
    {
      unsafe { return NativeSaveAll(); }
    }

    /// where it is all kept. empty when no project is open
    public static string Folder
    {
      get { unsafe { return Utf8Arg.Read(NativeFolder()); } }
    }

    /// a whole file of the game's own. null for a file there is none of
    public static byte[]? ReadBytes(string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        int size = NativeReadFile(name_utf8.Pointer, null, 0);
        if (size < 0)
        {
          return null;
        }
        byte[] bytes = new byte[size];
        if (size == 0)
        {
          return bytes;
        }
        fixed (byte* into = bytes)
        {
          /// it may have been written over between the two asks: what there was room for is what is given
          int now = NativeReadFile(name_utf8.Pointer, into, size);
          if (now < 0)
          {
            return null;
          }
          if (now < size)
          {
            Array.Resize(ref bytes, now);
          }
        }
        return bytes;
      }
    }

    public static bool WriteBytes(string name, ReadOnlySpan<byte> bytes)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        fixed (byte* from = bytes)
        {
          return NativeWriteFile(name_utf8.Pointer, from, bytes.Length);
        }
      }
    }

    /// null for a file there is none of
    public static string? ReadText(string name)
    {
      byte[]? bytes = ReadBytes(name);
      return bytes == null ? null : Encoding.UTF8.GetString(bytes);
    }

    public static bool WriteText(string name, string text) => WriteBytes(name, Encoding.UTF8.GetBytes(text ?? ""));

    public static bool HasFile(string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeHasFile(name_utf8.Pointer);
      }
    }

    /// false when there was no such file
    public static bool DeleteFile(string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeDeleteFile(name_utf8.Pointer);
      }
    }
  }

  /// one store of named values. a getter gives what it was told to when the store has no
  ///  such value or one of another kind; a setter is false for a name that is none
  public sealed class Store
  {
    public string Name { get; }

    internal Store(string name)
    {
      Name = name ?? "";
    }

    public bool Has(string key)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeHas(store_utf8.Pointer, key_utf8.Pointer);
      }
    }

    public long GetInt(string key, long otherwise = 0)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeGetInt(store_utf8.Pointer, key_utf8.Pointer, otherwise);
      }
    }

    public bool SetInt(string key, long value)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeSetInt(store_utf8.Pointer, key_utf8.Pointer, value);
      }
    }

    public float GetFloat(string key, float otherwise = 0f)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return (float)Storage.NativeGetFloat(store_utf8.Pointer, key_utf8.Pointer, otherwise);
      }
    }

    public bool SetFloat(string key, float value)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        /// the float's own digits, so that 0.1f is 0.1 in the file and not 0.10000000149011612
        double shown = float.IsFinite(value) ? double.Parse(value.ToString(CultureInfo.InvariantCulture), CultureInfo.InvariantCulture) : value;
        return Storage.NativeSetFloat(store_utf8.Pointer, key_utf8.Pointer, shown);
      }
    }

    public bool GetBool(string key, bool otherwise = false)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeGetBool(store_utf8.Pointer, key_utf8.Pointer, otherwise);
      }
    }

    public bool SetBool(string key, bool value)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeSetBool(store_utf8.Pointer, key_utf8.Pointer, value);
      }
    }

    public string GetString(string key, string otherwise = "")
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        using var otherwise_utf8 = new Utf8Arg(otherwise, stackalloc byte[Utf8Arg.StackSize]);
        return Utf8Arg.Read(Storage.NativeGetText(store_utf8.Pointer, key_utf8.Pointer, otherwise_utf8.Pointer));
      }
    }

    public bool SetString(string key, string value)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        using var value_utf8 = new Utf8Arg(value, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeSetText(store_utf8.Pointer, key_utf8.Pointer, value_utf8.Pointer);
      }
    }

    public Vec2 GetVec2(string key, Vec2 otherwise = default)
    {
      unsafe
      {
        float* parts = stackalloc float[4] { otherwise.X, otherwise.Y, 0f, 0f };
        GetVector(key, parts, 2);
        return new Vec2(parts[0], parts[1]);
      }
    }

    public Vec3 GetVec3(string key, Vec3 otherwise = default)
    {
      unsafe
      {
        float* parts = stackalloc float[4] { otherwise.X, otherwise.Y, otherwise.Z, 0f };
        GetVector(key, parts, 3);
        return new Vec3(parts[0], parts[1], parts[2]);
      }
    }

    public Vec4 GetVec4(string key, Vec4 otherwise = default)
    {
      unsafe
      {
        float* parts = stackalloc float[4] { otherwise.X, otherwise.Y, otherwise.Z, otherwise.W };
        GetVector(key, parts, 4);
        return new Vec4(parts[0], parts[1], parts[2], parts[3]);
      }
    }

    public bool SetVec2(string key, Vec2 value)
    {
      unsafe
      {
        float* parts = stackalloc float[4] { value.X, value.Y, 0f, 0f };
        return SetVector(key, parts, 2);
      }
    }

    public bool SetVec3(string key, Vec3 value)
    {
      unsafe
      {
        float* parts = stackalloc float[4] { value.X, value.Y, value.Z, 0f };
        return SetVector(key, parts, 3);
      }
    }

    public bool SetVec4(string key, Vec4 value)
    {
      unsafe
      {
        float* parts = stackalloc float[4] { value.X, value.Y, value.Z, value.W };
        return SetVector(key, parts, 4);
      }
    }

    /// false when there was no such value
    public bool Delete(string key)
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeRemove(store_utf8.Pointer, key_utf8.Pointer);
      }
    }

    /// every value of it
    public bool Clear()
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeClear(store_utf8.Pointer);
      }
    }

    /// written now. a game that dies while it is written keeps the file it had
    public bool Save()
    {
      unsafe
      {
        using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
        return Storage.NativeSave(store_utf8.Pointer);
      }
    }

    private unsafe void GetVector(string key, float* parts, int count)
    {
      using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
      using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
      Storage.NativeGetVector(store_utf8.Pointer, key_utf8.Pointer, parts, count);
    }

    private unsafe bool SetVector(string key, float* parts, int count)
    {
      using var store_utf8 = new Utf8Arg(Name, stackalloc byte[Utf8Arg.StackSize]);
      using var key_utf8 = new Utf8Arg(key, stackalloc byte[Utf8Arg.StackSize]);
      return Storage.NativeSetVector(store_utf8.Pointer, key_utf8.Pointer, parts, count);
    }
  }
}
