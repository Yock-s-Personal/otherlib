using System;
using System.Collections.Generic;
using OtherCsBindings;

namespace Other.Editor
{
  /// what one of the open project's load errors is about, which is what says whether it
  ///  can be tried again
  public enum LoadErrorKind
  {
    Scene = 0,
    ScriptProject,
    SceneGraph,
  }

  /// something the open project could not load
  public sealed class LoadProblem
  {
    public LoadErrorKind Kind { get; }
    /// the scene's name, the C# project's path, or "scene graph"
    public string Subject { get; }
    public string Message { get; }
    /// it is a scene the project dropped, which LoadRecovery.TryScene tries again
    public bool IsDroppedScene { get; }

    internal LoadProblem(LoadErrorKind kind, string subject, string message, bool is_dropped_scene)
    {
      Kind = kind;
      Subject = subject;
      Message = message;
      IsDroppedScene = is_dropped_scene;
    }
  }

  /// a scene the open project dropped because it could not be loaded
  public sealed class DroppedScene
  {
    public string Name { get; }
    public string File { get; }

    internal DroppedScene(string name, string file)
    {
      Name = name;
      File = file;
    }
  }

  /// a file whose last load as an asset failed
  public sealed class FailedAsset
  {
    public string File { get; }
    /// its kind in words, with its article: "a texture"
    public string Kind { get; }
    /// what the loader said, where it said anything
    public string Reason { get; }

    internal FailedAsset(string file, string kind, string reason)
    {
      File = file;
      Kind = kind;
      Reason = reason;
    }
  }

  /// what could not be loaded, and trying it again without opening the project again: the
  ///  scenes the project dropped, and the assets whose last load failed. an asset is kept
  ///  here until it loads or its project is closed
  public static unsafe class LoadRecovery
  {
    private const int kLoadErrors = 0;
    private const int kDroppedScenes = 1;
    private const int kFailedAssets = 2;
    private const int kName = 0;
    private const int kPath = 1;
    private const int kDetail = 2;

    [NativeFunction("EditorRecoveryRead")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativeRead;
    [NativeFunction("EditorRecoveryCount")]
    internal static delegate* unmanaged[Cdecl]<int, int> NativeCount;
    [NativeFunction("EditorRecoveryText")]
    internal static delegate* unmanaged[Cdecl]<int, int, int, byte*> NativeText;
    [NativeFunction("EditorRecoveryKind")]
    internal static delegate* unmanaged[Cdecl]<int, int, int> NativeKind;
    [NativeFunction("EditorRecoveryRetryScene")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*> NativeRetryScene;
    [NativeFunction("EditorRecoveryLoadAgain")]
    internal static delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeLoadAgain;

    private static ulong stamp;
    private static readonly List<LoadProblem> problems = new();
    private static readonly List<DroppedScene> dropped_scenes = new();
    private static readonly List<FailedAsset> failed_assets = new();

    /// changes when any of the lists is not what it was
    public static ulong Revision { get { Refresh(); return stamp; } }
    public static IReadOnlyList<LoadProblem> Problems { get { Refresh(); return problems; } }
    public static IReadOnlyList<DroppedScene> DroppedScenes { get { Refresh(); return dropped_scenes; } }
    /// scenes and the C# project are not among them: a scene is tried again by TryScene
    ///  and the C# project by a rebuild
    public static IReadOnlyList<FailedAsset> FailedAssets { get { Refresh(); return failed_assets; } }

    /// puts a dropped scene back among the project's scenes, to be loaded as any of them
    ///  is. true when it was put back: whether it then loads shows in Problems, where it
    ///  is again if it does not. false when it was not, and error says why
    public static bool TryScene(string name, out string error)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      error = Utf8Arg.Read(NativeRetryScene(name_utf8.Pointer));
      return error.Length == 0;
    }

    /// loads a file's asset again: one that is loaded is reloaded, one whose last load
    ///  failed is asked for anew. false when there is nothing of that file to load again,
    ///  which is so for a file the engine was never asked for and for a scene that failed
    public static bool LoadAgain(string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return NativeLoadAgain(file_utf8.Pointer);
    }

    private static string Text(int list, int index, int field)
    {
      return Utf8Arg.Read(NativeText(list, index, field));
    }

    private static void Refresh()
    {
      ulong now = NativeRead();
      if (now == stamp)
      {
        return;
      }
      stamp = now;

      dropped_scenes.Clear();
      int count = NativeCount(kDroppedScenes);
      for (int i = 0; i < count; ++i)
      {
        dropped_scenes.Add(new DroppedScene(Text(kDroppedScenes, i, kName), Text(kDroppedScenes, i, kPath)));
      }

      problems.Clear();
      count = NativeCount(kLoadErrors);
      for (int i = 0; i < count; ++i)
      {
        int kind = NativeKind(kLoadErrors, i);
        LoadErrorKind known = kind >= 0 && kind <= (int)LoadErrorKind.SceneGraph ? (LoadErrorKind)kind : LoadErrorKind.SceneGraph;
        string subject = Text(kLoadErrors, i, kName);
        bool is_dropped = known == LoadErrorKind.Scene && dropped_scenes.Exists(scene => scene.Name == subject);
        problems.Add(new LoadProblem(known, subject, Text(kLoadErrors, i, kDetail), is_dropped));
      }

      failed_assets.Clear();
      count = NativeCount(kFailedAssets);
      for (int i = 0; i < count; ++i)
      {
        failed_assets.Add(new FailedAsset(Text(kFailedAssets, i, kPath), Text(kFailedAssets, i, kName), Text(kFailedAssets, i, kDetail)));
      }
    }
  }
}
