using System;
using OtherCsBindings;

namespace Other
{
  /// the rendering pipelines: their names, their passes, and the values a pass's shader is
  ///  given. a value set here is given to the pass each frame, over what the pipeline's
  ///  file sets with 'set', until it is cleared or the play stops. it is the shader's
  ///  uniform of that name, and has to be of the uniform's kind: a float for a float, a
  ///  Vec3 for a vec3
  public static unsafe class Renderer
  {
    [NativeFunction("RendererPipelineCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativePipelineCount;
    [NativeFunction("RendererPipelineName")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativePipelineName;
    [NativeFunction("RendererPassCount")]
    internal static delegate* unmanaged[Cdecl]<byte*, int> NativePassCount;
    [NativeFunction("RendererPassName")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, byte*> NativePassName;
    [NativeFunction("RendererSetValue")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*, int, float*, NativeBool32> NativeSetValue;
    [NativeFunction("RendererSetWhole")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*, int, NativeBool32> NativeSetWhole;
    [NativeFunction("RendererGetValue")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*, float*, int> NativeGetValue;
    [NativeFunction("RendererClearValue")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, byte*, NativeBool32> NativeClearValue;
    [NativeFunction("RendererClearValues")]
    internal static delegate* unmanaged[Cdecl]<void> NativeClearValues;

    /// the names of the pipelines the engine draws with, in the order of the names
    public static string[] Pipelines
    {
      get
      {
        var names = new string[NativePipelineCount()];
        for (int at = 0; at < names.Length; at++)
        {
          names[at] = Utf8Arg.Read(NativePipelineName(at));
        }
        return names;
      }
    }

    /// a pipeline's passes, in the order its file has them; none for a pipeline there is not
    public static string[] Passes(string pipeline)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      var names = new string[NativePassCount(pipeline_utf8.Pointer)];
      for (int at = 0; at < names.Length; at++)
      {
        names[at] = Utf8Arg.Read(NativePassName(pipeline_utf8.Pointer, at));
      }
      return names;
    }

    /// false, with why in the log, for a pipeline or a pass there is not, and for a value
    ///  of another kind than the pipeline's file sets under the name
    public static bool SetValue(string pipeline, string pass, string name, float value)
    {
      float* numbers = stackalloc float[4] { value, 0f, 0f, 0f };
      return Set(pipeline, pass, name, 1, numbers);
    }

    public static bool SetValue(string pipeline, string pass, string name, Vec2 value)
    {
      float* numbers = stackalloc float[4] { value.X, value.Y, 0f, 0f };
      return Set(pipeline, pass, name, 2, numbers);
    }

    public static bool SetValue(string pipeline, string pass, string name, Vec3 value)
    {
      float* numbers = stackalloc float[4] { value.X, value.Y, value.Z, 0f };
      return Set(pipeline, pass, name, 3, numbers);
    }

    public static bool SetValue(string pipeline, string pass, string name, Vec4 value)
    {
      float* numbers = stackalloc float[4] { value.X, value.Y, value.Z, value.W };
      return Set(pipeline, pass, name, 4, numbers);
    }

    /// a whole number, for a shader's int
    public static bool SetValue(string pipeline, string pass, string name, int value)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      using var pass_utf8 = new Utf8Arg(pass, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return NativeSetWhole(pipeline_utf8.Pointer, pass_utf8.Pointer, name_utf8.Pointer, value);
    }

    /// the numbers the pass is given under the name, one to four of them: what a script
    ///  set, else what the pipeline's file sets. null where neither does
    public static float[]? GetValue(string pipeline, string pass, string name)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      using var pass_utf8 = new Utf8Arg(pass, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      float* numbers = stackalloc float[4];
      int count = NativeGetValue(pipeline_utf8.Pointer, pass_utf8.Pointer, name_utf8.Pointer, numbers);
      if (count <= 0)
      {
        return null;
      }
      var given = new float[count];
      for (int at = 0; at < count; at++)
      {
        given[at] = numbers[at];
      }
      return given;
    }

    /// the pass is given what its file sets again. false where a script had set nothing
    public static bool ClearValue(string pipeline, string pass, string name)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      using var pass_utf8 = new Utf8Arg(pass, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return NativeClearValue(pipeline_utf8.Pointer, pass_utf8.Pointer, name_utf8.Pointer);
    }

    /// every value a script set, of every pipeline. a play's stop does it
    public static void ClearValues()
    {
      NativeClearValues();
    }

    private static bool Set(string pipeline, string pass, string name, int count, float* numbers)
    {
      using var pipeline_utf8 = new Utf8Arg(pipeline, stackalloc byte[Utf8Arg.StackSize]);
      using var pass_utf8 = new Utf8Arg(pass, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return NativeSetValue(pipeline_utf8.Pointer, pass_utf8.Pointer, name_utf8.Pointer, count, numbers);
    }
  }
}
