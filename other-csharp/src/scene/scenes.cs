using System;
using System.Collections.Generic;
using System.Reflection;
using System.Text;
using OtherCsBindings;

namespace Other
{
  /// where a scene of the project is, between its file and the game
  public enum SceneLoadState
  {
    NotLoaded = 0,
    Loading = 1,
    Loaded = 2,
    Unloading = 3,
    /// its file is missing or could not be read
    Failed = 4,
    /// the project has no scene of that name
    Unknown = 5,
  }

  /// the project's scenes and the change from one to another. a change follows an edge of
  ///  the project's scene graph or is refused
  public static class Scenes
  {
    [NativeFunction("SceneLoad")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeLoad;

    [NativeFunction("SceneStateOf")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int> NativeStateOf;

    /// asks for a scene an edge leads to from the active scene to be loaded. a scene is
    ///  loaded with the scene that leads to it unless the edge says only when asked, and
    ///  this is the asking. false when it was refused, and the log says why: the project
    ///  has no such scene, or no edge leads to it. StateOf says when it is there
    public static bool Load(string scene_name)
    {
      unsafe
      {
        using var name = new Utf8Arg(scene_name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeLoad(name.Pointer);
      }
    }

    /// where the project's scene of that name is
    public static SceneLoadState StateOf(string scene_name)
    {
      unsafe
      {
        using var name = new Utf8Arg(scene_name, stackalloc byte[Utf8Arg.StackSize]);
        int state = NativeStateOf(name.Pointer);
        return state >= 0 && state <= (int)SceneLoadState.Unknown ? (SceneLoadState)state : SceneLoadState.Unknown;
      }
    }

    [NativeFunction("SceneChange")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeChange;

    /// asks for the project's scene of that name to become the active one. false when it
    ///  was refused, and the log says why: there is no way there from the scene that is
    ///  active, there is no such scene, or a change is already waiting. one that is taken
    ///  happens after the frame: first the functions on the way out, then the scene is
    ///  left and the other entered, then the functions on the way in. a change to a scene
    ///  that is not loaded is taken too: the scene is loaded first, the game goes on
    ///  meanwhile, and the change happens when it is there
    public static bool Change(string scene_name)
    {
      unsafe
      {
        using var name = new Utf8Arg(scene_name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeChange(name.Pointer);
      }
    }

    /// the names of the methods marked with [CallbackBinding] that a transition can run:
    ///  those that take the names of the scene left and the scene entered, or nothing. in
    ///  the order of the alphabet
    public static List<string> TransitionCallbacks()
    {
      var names = new List<string>();
      foreach (Callback callback in Callbacks.All())
      {
        if ((callback.Takes(typeof(string), typeof(string)) || callback.Takes()) && !names.Contains(callback.Name))
        {
          names.Add(callback.Name);
        }
      }
      names.Sort(StringComparer.Ordinal);
      return names;
    }

    /// a function a transition names: a static method that takes the names of the scene
    ///  left and the scene entered, or takes nothing. it is named by what [CallbackBinding]
    ///  calls it, "Levels.Begin", or by where it is written, "Game.Levels.Begin"
    private static MethodInfo? Find(string written, out bool takes_names)
    {
      takes_names = false;
      Callback? bound = Callbacks.Find(written);
      if (bound != null && bound.Takes(typeof(string), typeof(string)))
      {
        takes_names = true;
        return bound.Method;
      }
      if (bound != null && bound.Takes())
      {
        return bound.Method;
      }

      int dot = written.LastIndexOf('.');
      if (dot <= 0 || dot == written.Length - 1)
      {
        return null;
      }

      string type_name = written.Substring(0, dot);
      string method_name = written.Substring(dot + 1);
      const BindingFlags kStatic = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
      /// where more than one assembly has a type of the name, the one the engine means is
      ///  the only one looked in. a type the engine does not know is looked for in each
      Type? meant = ScriptTypes.Find(type_name);
      foreach (Assembly assembly in ScriptAssemblies.All)
      {
        Type? type = assembly.GetType(type_name);
        if (type == null || (meant != null && type != meant))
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
