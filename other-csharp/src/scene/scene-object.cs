using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using OtherCsBindings;

namespace Other
{
  /// an object of the scene, and the one way a script holds one. the engine makes one for
  ///  each object; whatever finds or creates an object hands back that one, so two
  ///  references to an object are the same reference
  public sealed class SceneObject : Core.OtherObject
  {
    [NativeFunction("GetWorldMatrix")]
    unsafe private static delegate* unmanaged[Cdecl]<UInt64, float*, void> NativeGetWorldMatrix;
    [NativeFunction("SceneObjectInstance")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, void*> NativeObjectInstance;
    [NativeFunction("SceneSetParent")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, UInt64, NativeBool32, NativeBool32> NativeSetParent;
    [NativeFunction("SceneMoveAmongSiblings")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, NativeBool32> NativeMoveAmongSiblings;
    [NativeFunction("SceneFindObjectWithTag")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, UInt64> NativeFindObjectWithTag;
    [NativeFunction("SceneFindObjectsWithTag")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, UInt64*, int*, int, void> NativeFindObjectsWithTag;
    [NativeFunction("SceneSendMessage")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, int, void*, int, int> NativeSendMessage;

    private Transform transform;
    /// one wrapper for each kind of component, made when it is first asked for
    private Dictionary<Type, Component> components;

    public SceneObject(IntPtr native_handle)
      : base(native_handle, ObjectType.SceneObject)
    {
    }

    /// the object the engine knows by that id; null when it knows none
    public static SceneObject FromId(ulong id)
    {
      if (id == 0)
      {
        return null;
      }
      unsafe
      {
        void* instance = NativeObjectInstance(id);
        return instance == null ? null : GCHandle.FromIntPtr((IntPtr)instance).Target as SceneObject;
      }
    }

    /// a new object, under parent when one is given and at the top of the scene otherwise
    public static SceneObject Create(string name, SceneObject parent = null)
    {
      SceneObject made = Scene.CreateObject(name);
      if (made != null && parent != null)
      {
        made.SetParent(parent, false);
      }
      return made;
    }

    /// null when the scene has no object of that name
    public static SceneObject Find(string name) => Scene.FindObjectByName(name);

    /// one object that has the tag; null when none has
    public static SceneObject FindWithTag(string tag)
    {
      unsafe
      {
        using var tag_utf8 = new Utf8Arg(tag, stackalloc byte[Utf8Arg.StackSize]);
        return FromId(NativeFindObjectWithTag(tag_utf8.Pointer));
      }
    }

    public static IReadOnlyList<SceneObject> FindAllWithTag(string tag)
    {
      unsafe
      {
        UInt64* ids = stackalloc UInt64[Scene.kMaxObjectQueryCount];
        int count = 0;
        using var tag_utf8 = new Utf8Arg(tag, stackalloc byte[Utf8Arg.StackSize]);
        NativeFindObjectsWithTag(tag_utf8.Pointer, ids, &count, Scene.kMaxObjectQueryCount);
        return FromIds(ids, count);
      }
    }

    internal static unsafe List<SceneObject> FromIds(UInt64* ids, int count)
    {
      var found = new List<SceneObject>(count);
      for (int i = 0; i < count; i++)
      {
        SceneObject one = FromId(ids[i]);
        if (one != null)
        {
          found.Add(one);
        }
      }
      return found;
    }

    /// false once the object has been destroyed. a reference to it can still be held, and
    ///  asking it anything else throws
    public bool IsAlive => ObjectID != 0;

    /// the id the engine knows the object by, for what has to be asked of it
    private ulong Live()
    {
      ulong id = ObjectID;
      if (id == 0)
      {
        throw new DestroyedObjectException("The scene object has been destroyed. Check IsAlive before using an object that may be gone.");
      }
      return id;
    }

    public string Name
    {
      get => Scene.GetObjectName(Live());
      set => Scene.SetObjectName(Live(), value);
    }

    /// off: it and what is under it are not drawn
    public bool Visible
    {
      get => Scene.GetObjectVisible(Live());
      set => Scene.SetObjectVisible(Live(), value);
    }

    /// asks each of the object's scripts that has a method by that name to run it, and
    ///  says how many did. a script without one is passed by, which is no error
    public int SendMessage(string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        return Math.Max(NativeSendMessage(Live(), name_utf8.Pointer, 0, null, 0), 0);
      }
    }

    /// the same with one value: what an event carries, a message carries. a method that
    ///  takes that value is run with it, and so is one that takes nothing
    public int SendMessage<T>(string name, T value)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        Core.ScriptValues.Pack(value, out Core.ScriptValues.Kind kind, out void* bytes, out int count);
        return Math.Max(NativeSendMessage(Live(), name_utf8.Pointer, (int)kind, bytes, count), 0);
      }
    }

    /// the object's own switch. off, it and all under it stop: not drawn, not in the game
    ///  UI, out of the physics world, silent, and their behaviours told OnDisable and not
    ///  called until it is on again, when they are told OnEnable. it is still found
    public bool Active
    {
      get => Scene.GetObjectActive(Live(), false);
      set => Scene.SetObjectActive(Live(), value);
    }

    /// whether it and everything above it are on
    public bool ActiveInScene => Scene.GetObjectActive(Live(), true);

    /// null for an object at the top of the scene
    public SceneObject Parent => FromId(Scene.GetParentId(Live()));

    public IReadOnlyList<SceneObject> Children
    {
      get
      {
        unsafe
        {
          UInt64* ids = stackalloc UInt64[Scene.kMaxObjectQueryCount];
          int count = 0;
          Scene.NativeGetChildrenIds(Live(), ids, &count, Scene.kMaxObjectQueryCount);
          return FromIds(ids, count);
        }
      }
    }

    /// puts the object under another, or at the top of the scene for null. keep_world
    ///  leaves it where it is in the world; without it, where it was under its old parent
    ///  is where it is under the new one. false when the parent is the object itself or
    ///  one under it
    /// its place among its parent's children: by -1 one earlier, by 1 one later, stopping
    ///  at either end. the order is the one a scene is saved in, and for the game's UI
    ///  the one it is drawn in, a later child over an earlier. false when it did not move
    public bool MoveAmongSiblings(int by)
    {
      unsafe
      {
        return NativeMoveAmongSiblings(Live(), by);
      }
    }

    public bool SetParent(SceneObject parent, bool keep_world = true)
    {
      ulong parent_id = parent != null ? parent.Live() : 0;
      unsafe { return NativeSetParent(Live(), parent_id, keep_world); }
    }

    public Transform Transform
    {
      get
      {
        if (transform == null)
        {
          transform = new Transform(ObjectID);
          transform.BindOwner(this);
        }
        return transform;
      }
    }

    public bool HasTag(string tag) => Scene.ObjectHasTag(Live(), tag);
    /// false where the tag's rule does not let it be put on this object (the main
    ///  camera's needs a camera, and one object has it): the log says why
    public bool AddTag(string tag) => Scene.AddObjectTag(Live(), tag);
    /// the tags it has. made each time it is asked for
    public IReadOnlyList<string> Tags => Scene.ObjectTags(Live());
    /// whether the tag could be put on it, and where not, why
    public bool CanAddTag(string tag, out string why) => Scene.CanTagObject(Live(), tag, out why) == TagAnswer.Yes;
    public void RemoveTag(string tag) => Scene.RemoveObjectTag(Live(), tag);

    /// a copy of the object and what is under it, beside it under another name
    ///  ("Enemy 2"). a copy of the top of a prefab's instance is an instance of it too
    public SceneObject? Duplicate()
    {
      unsafe
      {
        ulong copy = Scene.NativeDuplicateObject(Live());
        return copy != 0 ? FromId(copy) : null;
      }
    }

    /// the prefab the object was made from, as its scene names it; empty for an object
    ///  of none. PrefabTop is the object that was made from the prefab's top
    public string Prefab
    {
      get
      {
        Scene.ObjectPrefab(Live(), out string prefab);
        return prefab;
      }
    }

    public SceneObject? PrefabTop
    {
      get
      {
        ulong top = Scene.ObjectPrefab(Live(), out _);
        return top != 0 ? FromId(top) : null;
      }
    }

    /// the object, what is under it and their behaviours go. IsAlive is false afterwards
    public void Destroy()
    {
      Scene.DestroyObject(Live());
    }

    public Mat4 WorldMatrix
    {
      get
      {
        unsafe
        {
          float* ptr = stackalloc float[16];
          NativeGetWorldMatrix(Live(), ptr);
          return new Mat4(
            ptr[0], ptr[1], ptr[2], ptr[3],
            ptr[4], ptr[5], ptr[6], ptr[7],
            ptr[8], ptr[9], ptr[10], ptr[11],
            ptr[12], ptr[13], ptr[14], ptr[15]
          );
        }
      }
    }

    /// the same wrapper each time it is asked for, and one that follows the object
    public T GetComponent<T>()
      where T : Component
    {
      if (!HasComponent<T>())
      {
        throw new MissingComponentException($"SceneObject does not have component of type {typeof(T).Name}");
      }
      if (typeof(T) == typeof(Transform))
      {
        return (T)(Component)Transform;
      }

      components ??= new Dictionary<Type, Component>();
      if (!components.TryGetValue(typeof(T), out Component found))
      {
        found = (Activator.CreateInstance(typeof(T), ObjectID) as T)!;
        found.BindOwner(this);
        components[typeof(T)] = found;
      }
      return (T)found;
    }

    public bool HasComponent<T>()
      where T : Component
    {
      unsafe
      {
        return OtherABI.NativeHasComponent(Live(), Component.TypeId<T>());
      }
    }

    public void AddComponent<T>()
      where T : Component
    {
      unsafe
      {
        OtherABI.NativeAddComponent(Live(), Component.TypeId<T>());
      }
    }

    public void RemoveComponent<T>()
      where T : Component
    {
      unsafe
      {
        OtherABI.NativeRemoveComponent(Live(), Component.TypeId<T>());
      }
      components?.Remove(typeof(T));
    }

    public override string ToString() => IsAlive ? $"SceneObject({ObjectID}, \"{Name}\")" : "SceneObject(destroyed)";
  }
}
