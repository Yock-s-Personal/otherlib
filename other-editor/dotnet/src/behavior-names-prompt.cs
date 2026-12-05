using System.Collections.Generic;
using System.Reflection;
using Other.Core;
using Other.UI;
using OtherCsBindings;

namespace Other.Editor
{
  /// asks which language a behaviour's name means, once both C# and Lua have a behaviour
  ///  of that name and a scene or prefab of the project names it without saying. what is
  ///  picked is written into those files. left unanswered, the name means C#'s.
  ///  it is looked into when the project's Lua is run again and when its C# is loaded
  [SceneTool("behavior-names", Title = "Behavior Names", Always = true, Order = 100)]
  public class BehaviorNamesPrompt : SceneTool
  {
    private const string kPrompt = "Behavior In Two Languages";

    private sealed class AskedName
    {
      public string name = "";
      public string[] files = System.Array.Empty<string>();
    }

    private readonly List<AskedName> asked = new();
    private ulong lua_stamp = ulong.MaxValue;
    private static bool watching;
    private static bool scripts_loaded = true;

    /// its prompt is up: another prompt waits, as opening one closes the other
    internal static bool Asking { get; private set; }

    public override void OnSceneView()
    {
      if (!watching)
      {
        watching = true;
        ScriptAssemblies.Loaded += ScriptsLoaded;
        ScriptAssemblies.Unloading += ScriptsUnloading;
      }

      ulong stamp = BehaviorNames.LuaStamp;
      if (scripts_loaded || stamp != lua_stamp)
      {
        scripts_loaded = false;
        lua_stamp = stamp;
        Look();
      }
      Draw();
    }

    private static void ScriptsLoaded(Assembly assembly)
    {
      scripts_loaded = true;
    }

    private static void ScriptsUnloading(Assembly assembly)
    {
      if (assembly == typeof(BehaviorNamesPrompt).Assembly)
      {
        ScriptAssemblies.Loaded -= ScriptsLoaded;
        ScriptAssemblies.Unloading -= ScriptsUnloading;
        watching = false;
      }
    }

    private void Look()
    {
      asked.Clear();
      foreach (string name in BehaviorNames.InBothLanguages())
      {
        string[] files = BehaviorNames.PlainUses(name);
        if (files.Length > 0)
        {
          asked.Add(new AskedName { name = name, files = files });
        }
      }
      if (asked.Count > 0)
      {
        UIWidgets.OpenPopup(kPrompt);
      }
    }

    private void Draw()
    {
      Asking = UIWidgets.BeginPopupModal(kPrompt, (int)WindowFlags.AlwaysAutoResize);
      if (!Asking)
      {
        return;
      }

      UIWidgets.Text("These behaviors are written in both C# and Lua, and are named without a language.");
      UIWidgets.Text("Choose which one each name means: it is written into the files that use it.");
      AskedName? picked = null;
      bool picked_lua = false;
      for (int i = 0; i < asked.Count; i++)
      {
        UIWidgets.PushID(i);
        UIWidgets.Separator();
        UIWidgets.Text(asked[i].name);
        foreach (string file in asked[i].files)
        {
          UIWidgets.TextDisabled("  " + file);
        }
        if (UIWidgets.Button("C#", 90f))
        {
          picked = asked[i];
        }
        UIWidgets.SameLine();
        if (UIWidgets.Button("Lua", 90f))
        {
          picked = asked[i];
          picked_lua = true;
        }
        UIWidgets.PopID();
      }

      if (picked != null)
      {
        /// a scene that is loaded is changed where it is: one step, and unsaved until it is saved
        using (Edits.Begin("Behavior Language"))
        {
          BehaviorNames.WriteLanguage(picked.name, picked_lua);
        }
        asked.Remove(picked);
      }

      UIWidgets.Separator();
      bool leave = UIWidgets.Button("Leave as C#");
      if (leave)
      {
        asked.Clear();
      }
      if (asked.Count == 0)
      {
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndPopup();
    }
  }
}
