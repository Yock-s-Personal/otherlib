using System;
using System.Reflection;
using System.Text;
using OtherCsBindings;

namespace Other
{
  /// the project's scenes and the change from one to another. a change follows an edge of
  ///  the project's scene graph or is refused
  public static class Scenes
  {
    [NativeFunction("SceneChange")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeChange;

    /// asks for the project's scene of that name to become the active one. false when it
    ///  was refused, and the log says why: there is no way there from the scene that is
    ///  active, there is no such scene, or a change is already waiting. one that is taken
    ///  happens after the frame: first the functions on the way out, then the scene is
    ///  left and the other entered, then the functions on the way in
    public static bool Change(string scene_name)
    {
      unsafe
      {
        using var name = new Utf8Arg(scene_name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeChange(name.Pointer);
      }
    }

    /// a function a transition names, "Game.Levels.Begin": a static method that takes the
    ///  names of the scene left and the scene entered, or takes nothing
    private static MethodInfo? Find(string written, out bool takes_names)
    {
      takes_names = false;
      int dot = written.LastIndexOf('.');
      if (dot <= 0 || dot == written.Length - 1)
      {
        return null;
      }

      string type_name = written.Substring(0, dot);
      string method_name = written.Substring(dot + 1);
      const BindingFlags kStatic = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
      foreach (Assembly assembly in ScriptAssemblies.All)
      {
        Type? type = assembly.GetType(type_name);
        if (type == null)
        {
          continue;
        }

        MethodInfo? with_names = type.GetMethod(method_name, kStatic, null, new[] { typeof(string), typeof(string) }, null);
        if (with_names != null)
        {
          takes_names = true;
          return with_names;
        }
        MethodInfo? plain = type.GetMethod(method_name, kStatic, null, Type.EmptyTypes, null);
        if (plain != null)
        {
          return plain;
        }
      }
      return null;
    }

    private static unsafe string Read(IntPtr text, int length)
    {
      return text == IntPtr.Zero || length <= 0 ? "" : Encoding.UTF8.GetString((byte*)text, length);
    }

    /// called by the engine, by name: whether a transition's function is there to be run
    internal static int HasTransition(IntPtr written, int written_length)
    {
      return Find(Read(written, written_length), out _) != null ? 1 : 0;
    }

    /// called by the engine, by name, on the way out of a scene and on the way into one.
    ///  0 when there is no such function, 1 when it ran, 2 when it threw
    internal static int RunTransition(IntPtr written, int written_length, IntPtr from, int from_length, IntPtr to, int to_length)
    {
      string name = Read(written, written_length);
      MethodInfo? method = Find(name, out bool takes_names);
      if (method == null)
      {
        return 0;
      }

      try
      {
        method.Invoke(null, takes_names ? new object[] { Read(from, from_length), Read(to, to_length) } : null);
        return 1;
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"The transition function '{name}' threw: {e.InnerException ?? e}");
        return 2;
      }
    }
  }
}
