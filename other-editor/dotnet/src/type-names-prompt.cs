using System.Collections.Generic;
using System.Reflection;
using Other.Core;
using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  /// asks which assembly's type a name means, once more than one loaded script assembly
  ///  has a type of that name and the project file has no answer for it. what is picked
  ///  is written into the project file. left unanswered, the engine's rule decides.
  ///  it is looked into when script assemblies have loaded and when an answer changes
  [SceneTool("type-names", Title = "Type Names", Always = true, Order = 101)]
  public class TypeNamesPrompt : SceneTool
  {
    private const string kPrompt = "Type In Two Assemblies";
    private static readonly Vec4 kErrorRed = new Vec4(230f / 255f, 51f / 255f, 51f / 255f, 1f);

    private readonly List<SharedTypeName> asked = new();
    private ulong seen_stamp = ulong.MaxValue;
    private string refusal = "";
    private static bool watching;
    private static bool scripts_loaded = true;
    /// the names left to the rule, which are not asked about again while this project is
    ///  open in this run of the editor
    private static readonly HashSet<string> left = new();
    private static string left_in = "";

    /// a name that is not to be asked about: the rule was chosen for it
    public static void LeaveToRule(string name)
    {
      left.Add(name);
    }

    public override void OnSceneView()
    {
      if (!watching)
      {
        watching = true;
        ScriptAssemblies.Loaded += ScriptsLoaded;
        ScriptAssemblies.Unloading += ScriptsUnloading;
      }

      ulong stamp = TypeNames.Stamp;
      if (scripts_loaded || stamp != seen_stamp)
      {
        bool loaded = scripts_loaded;
        scripts_loaded = false;
        seen_stamp = stamp;
        Look(loaded);
      }
      Draw();
    }

    private static void ScriptsLoaded(Assembly assembly)
    {
      scripts_loaded = true;
    }

    private static void ScriptsUnloading(Assembly assembly)
    {
      if (assembly == typeof(TypeNamesPrompt).Assembly)
      {
        ScriptAssemblies.Loaded -= ScriptsLoaded;
        ScriptAssemblies.Unloading -= ScriptsUnloading;
        watching = false;
      }
    }

    /// loaded: script assemblies have loaded since the last look. only then is an answer
    ///  judged, as an assembly that is being loaded again is away for a while
    private void Look(bool loaded)
    {
      asked.Clear();
      if (!Project.IsOpen)
      {
        return;
      }
      if (Project.File != left_in)
      {
        left_in = Project.File;
        left.Clear();
      }

      (string Name, string Assembly)[] kept = loaded ? TypeNames.Kept() : System.Array.Empty<(string, string)>();
      foreach (SharedTypeName name in TypeNames.Shared())
      {
        if (name.Answer.Length > 0)
        {
          continue;
        }
        foreach ((string Name, string Assembly) answer in kept)
        {
          if (answer.Name == name.Name)
          {
            /// its answer names an assembly that is gone, or has the type no longer
            Debug.Warn($"The project's answer for the type '{name.Name}' was the one in '{answer.Assembly}', which has no type of that name now. The answer is dropped and the name is asked about again.");
            left.Remove(name.Name);
            string not_dropped = TypeNames.Forget(name.Name);
            if (not_dropped.Length > 0)
            {
              Debug.Warn($"The answer for '{name.Name}' could not be taken out of the project file: {not_dropped}");
            }
          }
        }
        if (!left.Contains(name.Name))
        {
          asked.Add(name);
        }
      }
    }

    /// a button for each assembly that has the name, and one for the rule. true when one
    ///  was pressed: assembly is the one picked, and empty for the rule
    internal static bool ChoiceButtons(SharedTypeName name, out string assembly)
    {
      assembly = "";
      bool pressed = false;
      for (int i = 0; i < name.Holders.Length; i++)
      {
        if (UIWidgets.Button(name.Holders[i].Label))
        {
          assembly = name.Holders[i].Assembly;
          pressed = true;
        }
        UIWidgets.SameLine();
      }
      if (UIWidgets.Button("Leave to the rule"))
      {
        assembly = "";
        pressed = true;
      }
      if (name.Holders.Length > 0)
      {
        UIWidgets.TextDisabled($"  By the rule it is the one in {name.Holders[0].Assembly}.");
      }
      return pressed;
    }

    private void Draw()
    {
      bool shown = UIWidgets.BeginPopupModal(kPrompt, (int)WindowFlags.AlwaysAutoResize);
      if (!shown)
      {
        /// one prompt at a time: opening this one would close the other
        if (asked.Count > 0 && !BehaviorNamesPrompt.Asking)
        {
          UIWidgets.OpenPopup(kPrompt);
        }
        return;
      }

      UIWidgets.Text("More than one loaded script assembly has a type of these names.");
      UIWidgets.Text("Choose the assembly whose type each name means: it is written into the project file.");
      SharedTypeName? picked = null;
      string picked_assembly = "";
      for (int i = 0; i < asked.Count; i++)
      {
        UIWidgets.PushID(i);
        UIWidgets.Separator();
        UIWidgets.Text($"{asked[i].Name}  ({asked[i].Kind})");
        if (ChoiceButtons(asked[i], out string assembly))
        {
          picked = asked[i];
          picked_assembly = assembly;
        }
        UIWidgets.PopID();
      }

      if (picked != null)
      {
        refusal = picked_assembly.Length > 0 ? TypeNames.Choose(picked.Name, picked_assembly) : "";
        if (refusal.Length == 0)
        {
          if (picked_assembly.Length == 0)
          {
            left.Add(picked.Name);
          }
          asked.Remove(picked);
        }
      }

      if (refusal.Length > 0)
      {
        UIWidgets.Separator();
        UIWidgets.TextColored(kErrorRed, refusal);
      }
      if (asked.Count == 0)
      {
        refusal = "";
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndPopup();
    }
  }
}
