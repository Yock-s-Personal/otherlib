using System;
using System.Collections.Generic;

namespace Other.Editor
{
  /// what the editor itself does to a file of a kind from its menu in the Asset Browser:
  ///  one line a thing
  internal static class EngineAssetActions
  {
    private static readonly List<AssetAction> registered = new();

    public static void Register()
    {
      if (registered.Count > 0)
      {
        return;
      }
      registered.Add(AssetActions.Register(AssetKind.Scene, "Add to the Project's Scenes", AddScene, 100));
      registered.Add(AssetActions.Register(AssetKind.ScriptProject, "Build Again", BuildAgain, 100));
    }

    public static void Remove()
    {
      foreach (AssetAction action in registered)
      {
        action.Dispose();
      }
      registered.Clear();
    }

    /// the scene is named for its file. one the project has already is refused by the graph
    private static string AddScene(Asset asset)
    {
      return SceneGraph.AddScene(System.IO.Path.GetFileNameWithoutExtension(asset.Name), asset.File);
    }

    private static string BuildAgain(Asset asset)
    {
      string project = ProjectScripts.ProjectPath;
      if (project.Length == 0 || !string.Equals(System.IO.Path.GetFullPath(project), System.IO.Path.GetFullPath(asset.File), StringComparison.OrdinalIgnoreCase))
      {
        return "The open project's scripts are not built from this C# project.";
      }
      ProjectScripts.RequestRebuild();
      return "";
    }
  }
}
