using System;
using System.Collections.Generic;
using Other.UI;

namespace Other.Editor
{
  /// what the editor itself can make in a folder: one line a kind. each writes the first
  ///  file of its kind, and the kind's own window does the rest
  internal static class EngineAssetCreators
  {
    private static readonly List<AssetCreator> registered = new();

    public static void Register()
    {
      if (registered.Count > 0)
      {
        return;
      }
      /// the orders leave room between them for what a project puts there
      registered.Add(AssetCreators.Register(new NewSceneDialog()));
      registered.Add(AssetCreators.Register("Material", ".oass", file => MaterialEdit.Create(file), 100));
      registered.Add(AssetCreators.Register(new TemplateDialog("Surface Shader", ".surface", 110, AssetTemplate.SurfaceShader,
        () => "A material's own shader. A material names it in its\nfile, or in the Material Editor.")));
      registered.Add(AssetCreators.Register("Surface Graph", ".oass", file => SurfaceGraphEdit.Create(file), 120));
      registered.Add(AssetCreators.Register("Animation Graph", ".oass", file => AnimationGraphEdit.Create(file), 200));
      registered.Add(AssetCreators.Register("Input Map", ".oass", file => AssetCreators.WriteTemplate(AssetTemplate.InputMap, file), 300));
      registered.Add(AssetCreators.Register(new TemplateDialog("Render Pipeline", ".oass", 400, AssetTemplate.RenderPipeline,
        () => "A copy of the engine's own. A project draws with the pipelines\nits file lists: [rendering] pipelines.")));
      registered.Add(AssetCreators.Register(new TemplateDialog("Script/C# Behavior", ".cs", 500, AssetTemplate.CsBehavior,
        () => ProjectScripts.ProjectPath.Length == 0 ? "The project has no C# project: nothing builds this file." : "")));
      registered.Add(AssetCreators.Register(new TemplateDialog("Script/Lua Behavior", ".lua", 510, AssetTemplate.LuaBehavior,
        () => "Found by its file's name, in the folders the project file\nlists: [scripting] lua-behaviors.")));
      registered.Add(AssetCreators.Register(new TemplateDialog("Script/Command Script", ".ocmd", 520, AssetTemplate.CommandScript,
        () => "The project's program is built from the scripts under assets/vm.")));
      registered.Add(AssetCreators.Register("Script/Declarations", ".oass", file => AssetCreators.WriteTemplate(AssetTemplate.Declarations, file), 530));
    }

    public static void Remove()
    {
      foreach (AssetCreator creator in registered)
      {
        creator.Dispose();
      }
      registered.Clear();
    }
  }

  /// one of the engine's kinds that is only used once something else names it: its
  ///  question says what does
  internal sealed class TemplateDialog : AssetCreateDialog
  {
    private readonly string menu;
    private readonly string ending;
    private readonly int order;
    private readonly AssetTemplate template;
    private readonly Func<string> hint;

    public TemplateDialog(string menu, string ending, int order, AssetTemplate template, Func<string> hint)
    {
      this.menu = menu;
      this.ending = ending;
      this.order = order;
      this.template = template;
      this.hint = hint;
    }

    public override string Menu => menu;
    public override string Ending => ending;
    public override int Order => order;

    public override bool Draw()
    {
      string said = hint();
      if (said.Length > 0)
      {
        UIWidgets.TextDisabled(said);
      }
      return true;
    }

    public override string Make(string folder, string name)
    {
      return AssetCreators.WriteTemplate(template, System.IO.Path.Combine(folder, name + ending));
    }
  }

  /// a scene's file, and whether the project's scene graph gets a scene of that name for
  ///  it. a file the graph does not name is a scene of no project
  internal sealed class NewSceneDialog : AssetCreateDialog
  {
    private bool joins = true;

    public override string Menu => "Scene";
    public override string Ending => ".oscn";
    public override int Order => 50;

    public override void Opened(string folder)
    {
      joins = true;
    }

    public override bool Draw()
    {
      UIWidgets.Checkbox("One of the project's scenes", ref joins);
      return true;
    }

    public override string Make(string folder, string name)
    {
      string file = System.IO.Path.Combine(folder, name + Ending);
      string refusal = AssetCreators.WriteTemplate(AssetTemplate.Scene, file);
      if (refusal.Length > 0 || !joins)
      {
        return refusal;
      }
      /// a name the graph refuses leaves no file
      refusal = SceneGraph.AddScene(name, file);
      if (refusal.Length > 0)
      {
        System.IO.File.Delete(file);
      }
      return refusal;
    }
  }
}
