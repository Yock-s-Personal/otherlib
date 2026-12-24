using System;
using System.Collections.Generic;
using Other.UI;

namespace Other.Editor
{
  /// what the editor itself opens each kind of asset with, for the kinds that need nothing
  ///  new: a scene of the project becomes the scene in the editor, a rendering pipeline
  ///  opens the pipeline editor, and a script or a surface shader is handed to the system
  internal static class AssetOpeners
  {
    private static readonly List<AssetEditor> registered = new();

    public static void Register()
    {
      if (registered.Count > 0)
      {
        return;
      }
      registered.Add(AssetEditors.Register(AssetKind.Scene, "Open in the Editor", OpenScene));
      registered.Add(AssetEditors.Register(AssetKind.RenderPipeline, "Open the Pipeline Editor", OpenPipelineEditor));
      foreach (AssetKind script in new[] { AssetKind.ScriptFile, AssetKind.ScriptProject, AssetKind.Script })
      {
        registered.Add(AssetEditors.Register(script, "Open with the System", OpenWithSystem));
      }
      registered.Add(AssetEditors.Register(".surface", "Open", OpenSurfaceShader));
    }

    public static void Remove()
    {
      foreach (AssetEditor editor in registered)
      {
        editor.Dispose();
      }
      registered.Clear();
    }

    private static string OpenScene(Asset asset)
    {
      SceneGraph.Follow();
      string file = Whole(asset.File);
      foreach (GraphScene scene in SceneGraph.Scenes)
      {
        /// the project file writes a scene's file from the folder the editor works in
        if (!string.Equals(Whole(scene.Path), file, StringComparison.OrdinalIgnoreCase))
        {
          continue;
        }
        foreach (ProjectScene listed in ProjectScenes.All)
        {
          if (listed.Name == scene.Name)
          {
            ProjectScenes.Activate(listed);
            return "";
          }
        }
        return $"'{scene.Name}' is a scene of the project that is not loaded.";
      }
      return "It is not a scene of the project: drag it onto the Scene Graph window to make it one.";
    }

    private static string Whole(string path)
    {
      try
      {
        return System.IO.Path.GetFullPath(path).Replace('\\', '/');
      }
      catch (Exception)
      {
        return path.Replace('\\', '/');
      }
    }

    private static string OpenPipelineEditor(Asset asset)
    {
      return Windows.Open("render-pipeline-editor") ? "" : "The pipeline editor could not be opened.";
    }

    private static string OpenWithSystem(Asset asset)
    {
      return Shell.Open(asset.File) ? "" : $"The system opened nothing for '{asset.Name}'.";
    }

    /// a shader with a graph of its name beside it is that graph's: what is typed into it
    ///  is lost at the graph's next save, so the graph is opened. any other is text, and
    ///  is handed to the system
    private static string OpenSurfaceShader(Asset asset)
    {
      if (Assets.Get(System.IO.Path.ChangeExtension(asset.File, ".oass")) is Asset graph && graph.Kind == AssetKind.SurfaceGraph)
      {
        return AssetEditors.Open(graph);
      }
      return OpenWithSystem(asset);
    }
  }
}
