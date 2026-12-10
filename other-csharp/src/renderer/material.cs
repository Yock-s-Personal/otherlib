using System.Collections.Generic;
using OtherCsBindings;

namespace Other
{
  /// what kind of value a parameter of a material is
  /// \note the engine's material_value::kind is the same list in the same order
  public enum MaterialValueKind
  {
    Float = 0,
    Vec2,
    Vec3,
    Vec4,
    Int,
    Bool,
  }

  /// how much of a surface its alpha covers: what a material's "alpha_mode" is, as a whole
  ///  number (Set("alpha_mode", (int)AlphaMode.Cutout)). Auto is see-through when the
  ///  colour's alpha is under 1; Cutout has no surface where the alpha is under "alpha_cutoff"
  /// \note the engine's alpha_mode is the same list in the same order
  public enum AlphaMode
  {
    Auto = 0,
    Opaque,
    Cutout,
    Blend,
  }

  /// one thing a pipeline has its materials say, with what it is when a material leaves
  ///  it unsaid
  public readonly struct MaterialParameter
  {
    public string Name { get; }
    public MaterialValueKind Kind { get; }
    /// a number in X; a whole number or a truth as a number in X
    public Vec4 Default { get; }

    public MaterialParameter(string name, MaterialValueKind kind, Vec4 otherwise)
    {
      Name = name;
      Kind = kind;
      Default = otherwise;
    }
  }

  /// a material that is loaded. a value set here is the material's for as long as it is
  ///  loaded, for every object drawn with it; its file is not written, and loading it again
  ///  gives what the file has. for one object's own values, Copy it under a name and give
  ///  the object the copy's Path
  public sealed unsafe class Material
  {
    [NativeFunction("MaterialMake")]
    internal static delegate* unmanaged[Cdecl]<byte*, ulong> NativeMake;
    [NativeFunction("MaterialCopy")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, ulong> NativeCopy;
    [NativeFunction("MaterialPath")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativePath;
    [NativeFunction("MaterialSetTexture")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*, NativeBool32> NativeSetTexture;
    [NativeFunction("MaterialGetTexture")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*> NativeGetTexture;
    [NativeFunction("MaterialSave")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*> NativeSave;
    [NativeFunction("MaterialSetSurface")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, NativeBool32> NativeSetSurface;
    [NativeFunction("MaterialGetSurface")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativeGetSurface;
    [NativeFunction("MaterialSurfaceParamCount")]
    internal static delegate* unmanaged[Cdecl]<ulong, int> NativeSurfaceParamCount;
    [NativeFunction("MaterialSurfaceParamAt")]
    internal static delegate* unmanaged[Cdecl]<ulong, int, int*, float*, byte*> NativeSurfaceParamAt;
    [NativeFunction("MaterialRelease")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeRelease;
    [NativeFunction("MaterialFind")]
    internal static delegate* unmanaged[Cdecl]<byte*, ulong> NativeFind;
    [NativeFunction("MaterialOfObject")]
    internal static delegate* unmanaged[Cdecl]<ulong, ulong> NativeOfObject;
    [NativeFunction("MaterialOfAsset")]
    internal static delegate* unmanaged[Cdecl]<ulong, ulong> NativeOfAsset;
    [NativeFunction("MaterialName")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativeName;
    [NativeFunction("MaterialGet")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, int*, float*, NativeBool32> NativeGet;
    [NativeFunction("MaterialSet")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, int, float*, NativeBool32> NativeSet;
    [NativeFunction("MaterialLayoutParamCount")]
    internal static delegate* unmanaged[Cdecl]<byte*, int> NativeLayoutParamCount;
    [NativeFunction("MaterialLayoutParamAt")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, int*, float*, byte*> NativeLayoutParamAt;
    [NativeFunction("MaterialLayoutSlotCount")]
    internal static delegate* unmanaged[Cdecl]<byte*, int> NativeLayoutSlotCount;
    [NativeFunction("MaterialLayoutSlotAt")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, byte*> NativeLayoutSlotAt;

    private readonly ulong handle;

    private Material(ulong handle)
    {
      this.handle = handle;
    }

    /// a material of the script's own, with no file and nothing said yet: a pipeline decides
    ///  whatever it leaves unsaid. its name is its asset: made again under a name, it is the
    ///  same material with nothing said. where nothing is drawn it is made of nothing, and
    ///  every Set answers false
    public Material(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      handle = NativeMake(name_utf8.Pointer);
    }

    /// another material under that name with what this one says now, for an object to have
    ///  values and textures the others drawn with this one do not. null when this one is
    ///  no longer loaded
    public Material? Copy(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      ulong made = NativeCopy(handle, name_utf8.Pointer);
      return made != 0 ? new Material(made) : null;
    }

    /// what RenderComponent.Material takes for it. empty once it is no longer loaded
    public string Path => Utf8Arg.Read(NativePath(handle));

    /// the loaded material of a file, by the path a scene names it by. null when the path
    ///  leads to no material that is loaded
    public static Material? Find(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      ulong found = NativeFind(path_utf8.Pointer);
      return found != 0 ? new Material(found) : null;
    }

    /// the material an object is drawn with in place of its model's own. null for none
    public static Material? Of(SceneObject item)
    {
      return OfObject(item.ObjectID);
    }

    /// the loaded material of an asset a script holds. null until it has loaded, and for
    ///  an asset that is no material
    public static Material? Of(AssetHold held)
    {
      ulong found = held != null ? NativeOfAsset(held.Id) : 0;
      return found != 0 ? new Material(found) : null;
    }

    internal static Material? OfObject(ulong object_id)
    {
      ulong found = NativeOfObject(object_id);
      return found != 0 ? new Material(found) : null;
    }

    /// what the material calls itself. empty once it is no longer loaded
    public string Name => Utf8Arg.Read(NativeName(handle));

    /// false when the material says nothing of that name, and the pipeline decides it
    public bool TryGet(string name, out MaterialValueKind kind, out Vec4 value)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      float* four = stackalloc float[4];
      int found_kind = 0;
      bool found = NativeGet(handle, name_utf8.Pointer, &found_kind, four);
      kind = found && found_kind >= 0 && found_kind <= (int)MaterialValueKind.Bool ? (MaterialValueKind)found_kind : MaterialValueKind.Float;
      value = found ? new Vec4(four[0], four[1], four[2], four[3]) : default;
      return found;
    }

    public float GetFloat(string name, float otherwise = 0f)
    {
      return TryGet(name, out _, out Vec4 value) ? value.X : otherwise;
    }

    public Vec4 GetVector(string name, Vec4 otherwise = default)
    {
      return TryGet(name, out _, out Vec4 value) ? value : otherwise;
    }

    /// each answers false when the material is no longer loaded
    public bool Set(string name, float value) => Set(name, MaterialValueKind.Float, new Vec4(value, 0f, 0f, 0f));
    public bool Set(string name, Vec2 value) => Set(name, MaterialValueKind.Vec2, new Vec4(value.X, value.Y, 0f, 0f));
    public bool Set(string name, Vec3 value) => Set(name, MaterialValueKind.Vec3, new Vec4(value.X, value.Y, value.Z, 0f));
    public bool Set(string name, Vec4 value) => Set(name, MaterialValueKind.Vec4, value);
    public bool Set(string name, int value) => Set(name, MaterialValueKind.Int, new Vec4(value, 0f, 0f, 0f));
    public bool Set(string name, bool value) => Set(name, MaterialValueKind.Bool, new Vec4(value ? 1f : 0f, 0f, 0f, 0f));

    /// a texture a script made, in the slot of that name; it is applied first if it never
    ///  was. the names of a pipeline's slots are TextureSlotsOf's
    public bool SetTexture(string slot, Texture texture)
    {
      if (texture == null || (!texture.Applied && !texture.Apply()))
      {
        return false;
      }
      return SetTexture(slot, texture.Path);
    }

    /// a texture the script holds
    public bool SetTexture(string slot, AssetHold held)
    {
      return held != null && SetTexture(slot, held.Path);
    }

    /// a texture by its path, read as any asset path is. false, with why in the log, when
    ///  the path leads to no texture
    public bool SetTexture(string slot, string path)
    {
      using var slot_utf8 = new Utf8Arg(slot, stackalloc byte[Utf8Arg.StackSize]);
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return NativeSetTexture(handle, slot_utf8.Pointer, path_utf8.Pointer);
    }

    /// the slot is left to what the pipeline draws with no texture
    public bool ClearTexture(string slot)
    {
      return SetTexture(slot, "");
    }

    /// the path the slot was given, as it was written. empty for a slot with nothing in it
    public string GetTexture(string slot)
    {
      using var slot_utf8 = new Utf8Arg(slot, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeGetTexture(handle, slot_utf8.Pointer));
    }

    /// the material's own shader (a .surface file), by the path it was given: as its file
    ///  wrote it, or as a script set it. empty for a material with none
    public string Surface => Utf8Arg.Read(NativeGetSurface(handle));

    /// gives the material a shader of its own, by a path read as any asset path is; an
    ///  empty path takes it away. false, with why in the log, when the path leads to no
    ///  file or the file is no surface shader. the shader's own numbers and pictures are
    ///  given with Set and SetTexture, under the names its file has for them
    public bool SetSurface(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      return NativeSetSurface(handle, path_utf8.Pointer);
    }

    /// the numbers the material's own shader has a material give it, each with what it
    ///  is when the material leaves it unsaid. empty for a material with no shader
    public List<MaterialParameter> SurfaceParameters()
    {
      var parameters = new List<MaterialParameter>();
      int count = NativeSurfaceParamCount(handle);
      float* four = stackalloc float[4];
      for (int i = 0; i < count; i++)
      {
        int kind = 0;
        string name = Utf8Arg.Read(NativeSurfaceParamAt(handle, i, &kind, four));
        if (kind >= 0)
        {
          parameters.Add(new MaterialParameter(name, (MaterialValueKind)kind, new Vec4(four[0], four[1], four[2], four[3])));
        }
      }
      return parameters;
    }

    /// the pictures the material's own shader reads, by the names SetTexture gives them under
    public List<string> SurfaceTextures()
    {
      var pictures = new List<string>();
      int count = NativeSurfaceParamCount(handle);
      float* four = stackalloc float[4];
      for (int i = 0; i < count; i++)
      {
        int kind = 0;
        string name = Utf8Arg.Read(NativeSurfaceParamAt(handle, i, &kind, four));
        if (kind < 0)
        {
          pictures.Add(name);
        }
      }
      return pictures;
    }

    /// lets go a material a script made or copied: what was drawn with it is drawn with its
    ///  model's own. false for a file's material, which is let go by what holds it
    public bool Release()
    {
      return NativeRelease(handle);
    }

    /// writes the material as it is now as a material's file (.oass), at a path
    ///  Assets.WriteBytes writes by. a slot that has a file is written with where that
    ///  file is from the material's own, as a material's file names its textures. a slot
    ///  that has a texture a script made has no file to name: save the texture and give
    ///  the slot its file first. empty when it was written; otherwise why it was not
    public string Save(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      string why = Utf8Arg.Read(NativeSave(handle, path_utf8.Pointer));
      if (why.Length == 0)
      {
        Assets.Refresh();
      }
      return why;
    }

    /// a value of a kind said outright: a number, a whole number or a truth is in X
    public bool Set(string name, MaterialValueKind kind, Vec4 value)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      float* four = stackalloc float[4];
      four[0] = value.X;
      four[1] = value.Y;
      four[2] = value.Z;
      four[3] = value.W;
      return NativeSet(handle, name_utf8.Pointer, (int)kind, four);
    }

    /// what a pipeline has its materials say, in its own order: "default-instancing" is
    ///  the pipeline scenes are drawn by. empty for a pipeline that is not there
    public static List<MaterialParameter> ParametersOf(string pipeline)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      var parameters = new List<MaterialParameter>();
      int count = NativeLayoutParamCount(pipeline_utf8.Pointer);
      float* four = stackalloc float[4];
      for (int i = 0; i < count; i++)
      {
        int kind = 0;
        string name = Utf8Arg.Read(NativeLayoutParamAt(pipeline_utf8.Pointer, i, &kind, four));
        parameters.Add(new MaterialParameter(name, (MaterialValueKind)kind, new Vec4(four[0], four[1], four[2], four[3])));
      }
      return parameters;
    }

    /// the textures a pipeline's materials can carry, by the names of their slots
    public static List<string> TextureSlotsOf(string pipeline)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      var slots = new List<string>();
      int count = NativeLayoutSlotCount(pipeline_utf8.Pointer);
      for (int i = 0; i < count; i++)
      {
        slots.Add(Utf8Arg.Read(NativeLayoutSlotAt(pipeline_utf8.Pointer, i)));
      }
      return slots;
    }
  }
}
