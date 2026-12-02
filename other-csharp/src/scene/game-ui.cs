using System;
using System.Reflection;
using System.Text;
using OtherCsBindings;

namespace Other
{
#nullable enable
  /// the game's UI as a script asks about it: what the pointer is doing to its buttons
  public static class GameUI
  {
    [NativeFunction("GameUIPointerOverUI")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32> NativePointerOverUI;
    [NativeFunction("GameUIHoveredButton")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64> NativeHoveredButton;
    [NativeFunction("GameUIPressedButton")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64> NativePressedButton;

    /// the pointer is over a button of the UI. a press is still a script's to read: it is
    ///  for the script to leave alone what was meant for the UI
    public static bool PointerOverUI { get { unsafe { return NativePointerOverUI(); } } }

    /// the object of the button under the pointer, and of the one a press is held on
    public static SceneObject? HoveredButton { get { unsafe { ulong id = NativeHoveredButton(); return id != 0 ? SceneObject.FromId(id) : null; } } }
    public static SceneObject? PressedButton { get { unsafe { ulong id = NativePressedButton(); return id != 0 ? SceneObject.FromId(id) : null; } } }

    /// the names of the methods marked with [CallbackBinding] that a click can run: those
    ///  that take the object clicked, or nothing. in the order of the alphabet
    public static System.Collections.Generic.List<string> ClickCallbacks()
    {
      var names = new System.Collections.Generic.List<string>();
      foreach (Callback callback in Callbacks.All())
      {
        if ((callback.Takes(typeof(SceneObject)) || callback.Takes()) && !names.Contains(callback.Name))
        {
          names.Add(callback.Name);
        }
      }
      names.Sort(StringComparer.Ordinal);
      return names;
    }

    /// a function a click runs: one a script marked [CallbackBinding] with the name, or a
    ///  static method by its type's full name and its own. it takes the object that was
    ///  clicked, or nothing
    private static MethodInfo? Find(string written, out bool takes_object)
    {
      takes_object = false;
      Callback? bound = Callbacks.Find(written);
      if (bound != null && bound.Takes(typeof(SceneObject)))
      {
        takes_object = true;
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
      foreach (Assembly assembly in ScriptAssemblies.All)
      {
        Type? type = assembly.GetType(type_name);
        if (type == null)
        {
          continue;
        }

        MethodInfo? with_object = type.GetMethod(method_name, kStatic, null, new[] { typeof(SceneObject) }, null);
        if (with_object != null)
        {
          takes_object = true;
          return with_object;
        }
        MethodInfo? plain = type.GetMethod(method_name, kStatic, null, Type.EmptyTypes, null);
        if (plain != null)
        {
          return plain;
        }
      }
      return null;
    }

    /// called by the engine, by name, for each function a clicked button names.
    ///  0 when there is no such function, 1 when it ran, 2 when it threw
    internal static unsafe int RunClick(IntPtr written, int written_length, ulong object_id)
    {
      string name = written == IntPtr.Zero || written_length <= 0 ? "" : Encoding.UTF8.GetString((byte*)written, written_length);
      MethodInfo? method = Find(name, out bool takes_object);
      if (method == null)
      {
        return 0;
      }

      try
      {
        method.Invoke(null, takes_object ? new object[] { SceneObject.FromId(object_id) } : null);
        return 1;
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"The click function '{name}' threw: {e.InnerException ?? e}");
        return 2;
      }
    }
  }
#nullable disable
}
