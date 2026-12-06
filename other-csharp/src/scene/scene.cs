using System;
using OtherCsBindings;

namespace Other
{
  public static class Scene
  {
    internal const int kMaxObjectQueryCount = 4096;

    [NativeFunction("SceneCreateObject")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float, float, float, UInt64> NativeCreateObject;
    [NativeFunction("SceneDestroyObject")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, void> NativeDestroyObject;
    [NativeFunction("SceneInstantiatePrefab")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, UInt64, UInt64> NativeInstantiatePrefab;
    [NativeFunction("SceneDuplicateObject")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt64> NativeDuplicateObject;
    [NativeFunction("SceneObjectPrefab")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, int, int*, UInt64> NativeObjectPrefab;
    [NativeFunction("SceneHasObject")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32> NativeHasObject;
    [NativeFunction("SceneGetObjectName")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGetObjectName;
    [NativeFunction("SceneSetObjectName")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeSetObjectName;
    [NativeFunction("SceneGetObjectIds")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64*, int*, int, void> NativeGetObjectIds;
    [NativeFunction("SceneGetObjectCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64> NativeGetObjectCount;
    [NativeFunction("SceneFindObjectByName")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, UInt64> NativeFindObjectByName;
    
    
    [NativeFunction("SceneGetParentId")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt64> NativeGetParentId;
    [NativeFunction("SceneGetChildrenIds")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt64*, int*, int, void> NativeGetChildrenIds;

    [NativeFunction("SceneObjectHasTag")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, NativeBool32> NativeObjectHasTag;
    [NativeFunction("SceneAddObjectTag")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, NativeBool32> NativeAddObjectTag;
    [NativeFunction("SceneObjectTags")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, int, int> NativeObjectTags;
    [NativeFunction("SceneCanTagObject")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, byte*, int, uint> NativeCanTagObject;
    [NativeFunction("SceneKnownTags")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, int> NativeKnownTags;
    [NativeFunction("SceneRemoveObjectTag")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeRemoveObjectTag;

    [NativeFunction("SceneRevision")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64> NativeRevision;
    [NativeFunction("SceneGetName")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*> NativeGetName;
    [NativeFunction("SceneGetClearColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<float*, void> NativeGetClearColor;
    [NativeFunction("SceneSetClearColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<float, float, float, float, void> NativeSetClearColor;
    [NativeFunction("SceneIsPlaying")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativeIsPlaying;
    [NativeFunction("SceneGetTopIds")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64*, int*, int, void> NativeGetTopIds;

    [NativeFunction("SceneGetObjectVisible")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32> NativeGetObjectVisible;
    [NativeFunction("SceneSetObjectVisible")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32, void> NativeSetObjectVisible;
    [NativeFunction("SceneGetObjectActive")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32, NativeBool32> NativeGetObjectActive;
    [NativeFunction("SceneSetObjectActive")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, NativeBool32, void> NativeSetObjectActive;
    [NativeFunction("SceneInstantiatePrefabAt")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, UInt64, float, float, float, float, float, float, float, UInt64> NativeInstantiatePrefabAt;

    /// a new object at the top of the scene. null when there is no scene to make it in
    public static SceneObject CreateObject(string name, Vec3 position = default)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        return SceneObject.FromId(NativeCreateObject(name_utf8.Pointer, position.X, position.Y, position.Z));
      }
    }

    /// lays a prefab down: an object for each the prefab has, under a parent or at the
    ///  top of the scene. the prefab is named as a scene names it
    ///  ("my-game://assets/prefabs/enemy.oprefab") or by its path. the top of what was
    ///  made; null, and why in the log, when the prefab cannot be read
    public static SceneObject? Instantiate(string prefab, SceneObject? parent = null)
    {
      unsafe
      {
        using var prefab_utf8 = new Utf8Arg(prefab, stackalloc byte[Utf8Arg.StackSize]);
        ulong made = NativeInstantiatePrefab(prefab_utf8.Pointer, parent != null ? parent.ObjectID : 0);
        return made != 0 ? SceneObject.FromId(made) : null;
      }
    }

    /// the same, the top put at a place in the world
    public static SceneObject? Instantiate(string prefab, Vec3 position, SceneObject? parent = null)
    {
      return Instantiate(prefab, position, Quaternion.Identity, parent);
    }

    /// the same, the top put at a place and a turn in the world. it is there before any
    ///  script of what was made is told it is awake: an Awake reads where it was put
    public static SceneObject? Instantiate(string prefab, Vec3 position, Quaternion rotation, SceneObject? parent = null)
    {
      unsafe
      {
        using var prefab_utf8 = new Utf8Arg(prefab, stackalloc byte[Utf8Arg.StackSize]);
        ulong made = NativeInstantiatePrefabAt(prefab_utf8.Pointer, parent != null ? parent.ObjectID : 0, position.X, position.Y, position.Z, rotation.X, rotation.Y, rotation.Z,
                                               rotation.W);
        return made != 0 ? SceneObject.FromId(made) : null;
      }
    }

    /// the top of the prefab's instance an object is part of, and the prefab it names.
    ///  0 and nothing for an object of no prefab
    public static ulong ObjectPrefab(ulong id, out string prefab)
    {
      unsafe
      {
        Span<byte> text = stackalloc byte[512];
        int size = 0;
        ulong top;
        fixed (byte* at = text)
        {
          top = NativeObjectPrefab(id, at, text.Length, &size);
        }
        if (top != 0 && size >= text.Length)
        {
          byte[] longer = new byte[size + 1];
          fixed (byte* at = longer)
          {
            top = NativeObjectPrefab(id, at, longer.Length, &size);
          }
          prefab = System.Text.Encoding.UTF8.GetString(longer, 0, Math.Min(size, longer.Length - 1));
          return top;
        }
        prefab = top != 0 ? System.Text.Encoding.UTF8.GetString(text[..Math.Max(size, 0)]) : "";
        return top;
      }
    }

    public static void DestroyObject(ulong id)
    {
      unsafe { NativeDestroyObject(id); }
    }

    public static bool HasObject(ulong id)
    {
      unsafe { return NativeHasObject(id); }
    }

    public static string GetObjectName(ulong id)
    {
      unsafe
      {
        return Utf8Arg.Read(NativeGetObjectName(id));
      }
    }

    public static void SetObjectName(ulong id, string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        NativeSetObjectName(id, name_utf8.Pointer);
      }
    }

    public static ulong GetObjectCount()
    {
      unsafe { return NativeGetObjectCount(); }
    }

    /// null when the scene has no object of that name
    public static SceneObject FindObjectByName(string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        return SceneObject.FromId(NativeFindObjectByName(name_utf8.Pointer));
      }
    }

        public static ulong[] GetAllObjectIds()
    {
      unsafe
      {
        UInt64* buffer = stackalloc UInt64[kMaxObjectQueryCount];
        int count = 0;
        NativeGetObjectIds(buffer, &count, kMaxObjectQueryCount);
        ulong[] result = new ulong[count];
        for (int i = 0; i < count; i++)
          result[i] = buffer[i];
        return result;
      }
    }

    /// goes up whenever what a list of the scene's objects would show changes (an object is
    ///  made, destroyed, renamed, moved under another, hidden, shown or tagged) and when
    ///  another scene becomes the one in use. what is read from a scene to be drawn every
    ///  frame is kept, and read again only when this has moved. 0 while there is no scene
    public static ulong Revision
    {
      get { unsafe { return NativeRevision(); } }
    }

    public static string Name
    {
      get { unsafe { return Utf8Arg.Read(NativeGetName()); } }
    }

    /// what the scene is cleared to before it is drawn: what shows where nothing is
    public static Color ClearColor
    {
      get
      {
        unsafe
        {
          float* color = stackalloc float[4];
          NativeGetClearColor(color);
          return new Color(color[0], color[1], color[2], color[3]);
        }
      }
      set { unsafe { NativeSetClearColor(value.R, value.G, value.B, value.A); } }
    }

    /// the scene is being played, and not edited
    public static bool IsPlaying
    {
      get { unsafe { return NativeIsPlaying(); } }
    }

    /// the objects at the top of the scene, in its order
    public static ulong[] GetTopObjectIds()
    {
      unsafe
      {
        UInt64* buffer = stackalloc UInt64[kMaxObjectQueryCount];
        int count = 0;
        NativeGetTopIds(buffer, &count, kMaxObjectQueryCount);
        ulong[] result = new ulong[count];
        for (int i = 0; i < count; i++)
          result[i] = buffer[i];
        return result;
      }
    }

    public static ulong GetParentId(ulong id)
    {
      unsafe { return NativeGetParentId(id); }
    }

    public static ulong[] GetChildrenIds(ulong id)
    {
      unsafe
      {
        UInt64* buffer = stackalloc UInt64[kMaxObjectQueryCount];
        int count = 0;
        NativeGetChildrenIds(id, buffer, &count, kMaxObjectQueryCount);
        ulong[] result = new ulong[count];
        for (int i = 0; i < count; i++)
          result[i] = buffer[i];
        return result;
      }
    }

    // -- Tags

    public static bool ObjectHasTag(ulong id, string tag)
    {
      unsafe
      {
        using var tag_utf8 = new Utf8Arg(tag, stackalloc byte[Utf8Arg.StackSize]);
        return NativeObjectHasTag(id, tag_utf8.Pointer);
      }
    }
    /// false where the tag's rule does not let it be put on the object: the log says why
    public static bool AddObjectTag(ulong id, string tag)
    {
      unsafe
      {
        using var tag_utf8 = new Utf8Arg(tag, stackalloc byte[Utf8Arg.StackSize]);
        return NativeAddObjectTag(id, tag_utf8.Pointer);
      }
    }

    /// the tags the object has, in the order they were put on it
    public static string[] ObjectTags(ulong id)
    {
      unsafe
      {
        byte* text = stackalloc byte[kTagText];
        int size = NativeObjectTags(id, text, kTagText);
        return size > 0 && size < kTagText ? Utf8Arg.Read(text).Split('\n', StringSplitOptions.RemoveEmptyEntries) : Array.Empty<string>();
      }
    }

    /// whether the tag can be put on the object, and where it cannot, why as a sentence
    public static TagAnswer CanTagObject(ulong id, string tag, out string why)
    {
      unsafe
      {
        using var tag_utf8 = new Utf8Arg(tag, stackalloc byte[Utf8Arg.StackSize]);
        byte* said = stackalloc byte[kTagText];
        said[0] = 0;
        var answer = (TagAnswer)NativeCanTagObject(id, tag_utf8.Pointer, said, kTagText);
        why = answer == TagAnswer.Yes ? "" : Utf8Arg.Read(said);
        return answer;
      }
    }

    /// the tags there are to choose from: those that have a rule, the engine's first, then
    ///  those an object of the scene has. made each time it is asked for
    public static TagInfo[] KnownTags
    {
      get
      {
        unsafe
        {
          byte[] text = new byte[4096];
          int size;
          fixed (byte* at = text)
          {
            size = NativeKnownTags(at, text.Length);
          }
          if (size >= text.Length)
          {
            text = new byte[size + 1];
            fixed (byte* at = text)
            {
              size = NativeKnownTags(at, text.Length);
            }
          }
          if (size <= 0 || size >= text.Length)
          {
            return Array.Empty<TagInfo>();
          }
          string[] lines = System.Text.Encoding.UTF8.GetString(text, 0, size).Split('\n', StringSplitOptions.RemoveEmptyEntries);
          var known = new TagInfo[lines.Length];
          for (int i = 0; i < lines.Length; i++)
          {
            string[] parts = lines[i].Split('\t');
            known[i] = new TagInfo(parts[0], parts.Length > 1 && int.TryParse(parts[1], out int most) ? most : 0, parts.Length > 2 ? parts[2] : "");
          }
          return known;
        }
      }
    }

    private const int kTagText = 2048;
    public static void RemoveObjectTag(ulong id, string tag)
    {
      unsafe
      {
        using var tag_utf8 = new Utf8Arg(tag, stackalloc byte[Utf8Arg.StackSize]);
        NativeRemoveObjectTag(id, tag_utf8.Pointer);
      }
    }

    // -- Visibility

    public static bool GetObjectVisible(ulong id) { unsafe { return NativeGetObjectVisible(id); } }
    public static void SetObjectVisible(ulong id, bool visible) { unsafe { NativeSetObjectVisible(id, visible); } }
    public static bool GetObjectActive(ulong id, bool in_scene) { unsafe { return NativeGetObjectActive(id, in_scene); } }
    public static void SetObjectActive(ulong id, bool active) { unsafe { NativeSetObjectActive(id, active); } }
  }
}