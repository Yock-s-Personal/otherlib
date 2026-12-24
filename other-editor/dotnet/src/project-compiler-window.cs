using System;
using System.Collections.Generic;
using Other.UI;

namespace Other.Editor
{
  /// packages the open project: the choices a compile takes, what it will build from, a
  ///  button that runs it, and what came of it. the compile itself is the editor's
  ///  (Compile); this window is what is drawn over it
  [EditorWindow("project-compiler", Title = "Compile Project", DefaultWidth = 560f, DefaultHeight = 680f)]
  public class ProjectCompilerWindow : UIWindow
  {
    private const int kNameLength = 128;
    private const int kPathLength = 512;
    private const float kListHeight = 110f;
    private const string kUnsavedPrompt = "Unsaved Scene";
    private const ChildFlags kListFlags = ChildFlags.Borders | ChildFlags.ResizeY;

    /// what is typed and chosen here. it is filled from the project when another project
    ///  is shown, and kept while the same one is read again
    private string shown_project = "";
    private string public_name = "";
    private string output_folder = "";
    private string starting_scene = "";
    private string main_pipeline = "";
    private PackageKind kind;
    private CompileScripts scripts;

    /// text made from the compile, made again only when the compile says it changed
    private bool read;
    private ulong shown_revision;
    private string left_out_text = "";
    private string was_left_out_text = "";
    private string packaged_text = "";

    /// why Compile is not offered, worked out again only when what it depends on changes
    private string reason = "";
    private string reason_name = "";
    private string name_problem = "";
    /// why a compile could not be started; cleared by the next attempt
    private string start_error = "";

    /// the files picked in the Left Out list, as it names them, and the one last clicked,
    ///  which a click with Shift selects from
    private readonly HashSet<string> picked = new();
    private string anchor = "";
    private string keep_label = "";
    /// why the project file's keep list could not be written; cleared by the next attempt
    private string keep_error = "";

    private Vec4 error_red;

    protected override void OnRenderBody()
    {
      CompileState state = Compile.Poll();
      if (state == CompileState.NoProject)
      {
        UIWidgets.TextDisabled("No project is open.");
        return;
      }
      if (state == CompileState.Loading)
      {
        UIWidgets.TextDisabled("The project is still loading.");
        return;
      }

      error_red = Theme.Color("core.friendly_error_red");
      if (!read || Compile.Revision != shown_revision)
      {
        read = true;
        shown_revision = Compile.Revision;
        Refresh();
      }

      DrawChoices();
      DrawContents();
      DrawCompile();
      DrawResult();
    }

    private void Refresh()
    {
      /// what was typed for one project is not carried to the next
      if (Compile.ProjectFile != shown_project)
      {
        shown_project = Compile.ProjectFile;
        public_name = Compile.PublicName;
        output_folder = Compile.DefaultOutputFolder;
        starting_scene = "";
        main_pipeline = "";
        scripts = Compile.Scripts;
      }
      if (!Contains(Compile.Scenes, starting_scene))
      {
        starting_scene = Compile.StartingScene;
      }
      if (!Contains(Compile.Pipelines, main_pipeline))
      {
        main_pipeline = Compile.MainPipeline;
      }

      left_out_text = $"{Compile.LeftOut.Count} file(s) that nothing in the project uses will be left out ({Compile.LeftOutSize}). Select the ones the game loads by path and keep them: they are named in [package] keep.";
      /// what is no longer left out is no longer picked
      picked.RemoveWhere(name => !Contains(Compile.LeftOut, name));
      if (!picked.Contains(anchor))
      {
        anchor = "";
      }
      keep_label = $"Keep Selected ({picked.Count})###keep-selected";
      was_left_out_text = $"{Compile.WasLeftOut.Count} file(s) that nothing in the project uses were left out ({Compile.WasLeftOutSize}). Name the ones the game loads by path in [package] keep.";
      packaged_text = $"Packaged as {Compile.Package}";
      reason_name = "\0";
    }

    private static bool Contains(IReadOnlyList<string> names, string name)
    {
      for (int i = 0; i < names.Count; i++)
      {
        if (names[i] == name)
        {
          return true;
        }
      }
      return false;
    }

    private void KindChoice(string label, PackageKind choice)
    {
      if (UIWidgets.RadioButton(label, kind == choice))
      {
        kind = choice;
      }
    }

    private void ScriptsChoice(string label, CompileScripts choice)
    {
      if (UIWidgets.RadioButton(label, scripts == choice))
      {
        scripts = choice;
      }
    }

    /// a combo over names. true when another was chosen
    private static bool NameCombo(string id, IReadOnlyList<string> names, ref string chosen)
    {
      bool changed = false;
      UIWidgets.SetNextItemWidth(UIWidgets.GetContentRegionAvail().X);
      if (UIWidgets.BeginCombo(id, chosen.Length == 0 ? "choose one" : chosen))
      {
        for (int i = 0; i < names.Count; i++)
        {
          if (UIWidgets.Selectable(names[i], names[i] == chosen) && names[i] != chosen)
          {
            chosen = names[i];
            changed = true;
          }
        }
        UIWidgets.EndCombo();
      }
      return changed;
    }

    private void ErrorText(string text)
    {
      UIWidgets.PushStyleColor(StyleColor.Text, error_red);
      UIWidgets.TextWrapped(text);
      UIWidgets.PopStyleColor();
    }

    private void DrawChoices()
    {
      UIWidgets.SeparatorText("Package");
      Widgets.PropertyDisplay("Project", shown_project);
      Widgets.PropertyText("Public name", ref public_name);

      Widgets.BeginPropertyRow("Output folder");
      UIWidgets.SetNextItemWidth(UIWidgets.GetContentRegionAvail().X - 90f);
      UIWidgets.InputText("##output-folder", ref output_folder, kPathLength);
      UIWidgets.SameLine();
      if (UIWidgets.Button("Browse..."))
      {
        Dialogs.PickFolder(folder => output_folder = folder);
      }
      Widgets.EndPropertyRow();

      /// the build of the engine the package is made from; one that is not built is refused
      ///  when the compile starts, with the build to make
      Widgets.BeginPropertyRow("Configuration");
      KindChoice("Release", PackageKind.Release);
      UIWidgets.SameLine();
      KindChoice("Debug", PackageKind.Debug);
      UIWidgets.SameLine();
      KindChoice("Profile", PackageKind.Profile);
      UIWidgets.SameLine();
      KindChoice("Debug Profile", PackageKind.DebugProfile);
      Widgets.EndPropertyRow();

      Widgets.BeginPropertyRow("Scripts");
      ScriptsChoice("As the package##scripts", CompileScripts.AsThePackage);
      UIWidgets.SameLine();
      ScriptsChoice("Debug##scripts", CompileScripts.Debug);
      UIWidgets.SameLine();
      ScriptsChoice("Release##scripts", CompileScripts.Release);
      Widgets.EndPropertyRow();

      Widgets.BeginPropertyRow("Starting scene");
      NameCombo("##starting-scene", Compile.Scenes, ref starting_scene);
      Widgets.EndPropertyRow();

      /// with one pipeline there is nothing to choose
      if (Compile.Pipelines.Count > 1)
      {
        Widgets.BeginPropertyRow("Main pipeline");
        NameCombo("##main-pipeline", Compile.Pipelines, ref main_pipeline);
        Widgets.EndPropertyRow();
      }
      else
      {
        Widgets.PropertyDisplay("Main pipeline", main_pipeline.Length == 0 ? "none" : main_pipeline);
      }
    }

    private void DrawContents()
    {
      UIWidgets.SeparatorText("Boot Program");
      IReadOnlyList<string> sources = Compile.VmSources;
      if (sources.Count == 0)
      {
        UIWidgets.TextDisabled("The project has no VM sources. The boot program only loads the project.");
      }
      else
      {
        if (UIWidgets.BeginChild("##vm-sources", 0f, kListHeight, kListFlags))
        {
          Bullets(sources);
          Bullets(Compile.Hooks);
        }
        UIWidgets.EndChild();
      }

      IReadOnlyList<string> problems = Compile.Problems;
      for (int i = 0; i < problems.Count; i++)
      {
        UIWidgets.Bullet();
        ErrorText(problems[i]);
      }

      UIWidgets.SeparatorText("Left Out");
      IReadOnlyList<string> left_out = Compile.LeftOut;
      if (left_out.Count == 0)
      {
        UIWidgets.TextDisabled("Every model, texture, material, sound and scene of the project is used.");
      }
      else
      {
        UIWidgets.TextWrapped(left_out_text);
        if (UIWidgets.BeginChild("##will-be-left-out", 0f, kListHeight, kListFlags))
        {
          for (int i = 0; i < left_out.Count; i++)
          {
            if (UIWidgets.Selectable(left_out[i], picked.Contains(left_out[i])))
            {
              Pick(left_out, i);
            }
          }
        }
        UIWidgets.EndChild();
        UIWidgets.BeginDisabled(picked.Count == 0 || Compile.Running);
        if (UIWidgets.SmallButton(keep_label))
        {
          KeepPicked();
        }
        UIWidgets.EndDisabled();
        UIWidgets.SameLine();
      }
      if (UIWidgets.SmallButton("Refresh"))
      {
        Compile.Refresh();
      }
      if (keep_error.Length > 0)
      {
        ErrorText(keep_error);
      }
      DrawKept();
    }

    /// a click picks that file alone, with Ctrl it is added or taken away, and with Shift
    ///  every file from the one last clicked to it is picked
    private void Pick(IReadOnlyList<string> left_out, int index)
    {
      KeyMods mods = UIWidgets.KeyMods;
      int from = -1;
      for (int i = 0; mods.HasFlag(KeyMods.Shift) && i < left_out.Count; i++)
      {
        if (left_out[i] == anchor)
        {
          from = i;
        }
      }
      if (from >= 0)
      {
        if (!mods.HasFlag(KeyMods.Ctrl))
        {
          picked.Clear();
        }
        for (int i = Math.Min(from, index); i <= Math.Max(from, index); i++)
        {
          picked.Add(left_out[i]);
        }
      }
      else if (mods.HasFlag(KeyMods.Ctrl))
      {
        if (!picked.Remove(left_out[index]))
        {
          picked.Add(left_out[index]);
        }
        anchor = left_out[index];
      }
      else
      {
        picked.Clear();
        picked.Add(left_out[index]);
        anchor = left_out[index];
      }
      keep_label = $"Keep Selected ({picked.Count})###keep-selected";
    }

    /// the picked files are added to what the project file keeps, in the list's order
    private void KeepPicked()
    {
      var kept = new List<string>(Compile.Keep);
      IReadOnlyList<string> left_out = Compile.LeftOut;
      for (int i = 0; i < left_out.Count; i++)
      {
        if (picked.Contains(left_out[i]))
        {
          kept.Add(left_out[i]);
        }
      }
      keep_error = Compile.SetKeep(kept);
    }

    /// what the project file keeps, each with a button that takes it out of the file again
    private void DrawKept()
    {
      IReadOnlyList<string> kept = Compile.Keep;
      if (kept.Count == 0)
      {
        return;
      }
      UIWidgets.SeparatorText("Kept");
      UIWidgets.TextWrapped("What [package] keep names goes into every package, used or not.");
      int removed = -1;
      UIWidgets.BeginDisabled(Compile.Running);
      if (UIWidgets.BeginChild("##kept", 0f, kListHeight, kListFlags))
      {
        for (int i = 0; i < kept.Count; i++)
        {
          UIWidgets.PushID(i);
          if (UIWidgets.SmallButton("x"))
          {
            removed = i;
          }
          UIWidgets.PopID();
          UIWidgets.SameLine();
          UIWidgets.Text(kept[i]);
        }
      }
      UIWidgets.EndChild();
      UIWidgets.EndDisabled();
      if (removed >= 0)
      {
        var left = new List<string>(kept);
        left.RemoveAt(removed);
        keep_error = Compile.SetKeep(left);
      }
    }

    private static void Bullets(IReadOnlyList<string> lines)
    {
      for (int i = 0; i < lines.Count; i++)
      {
        UIWidgets.Bullet();
        UIWidgets.Text(lines[i]);
      }
    }

    private static void Lines(IReadOnlyList<string> lines)
    {
      for (int i = 0; i < lines.Count; i++)
      {
        UIWidgets.Text(lines[i]);
      }
    }

    /// why Compile is not offered; empty when it is
    private string BlockingReason()
    {
      if (Compile.Problems.Count > 0)
      {
        return "The project has problems that stop a compile.";
      }
      /// the name is asked about only when it is another name: the answer is a new string
      if (public_name != reason_name)
      {
        reason_name = public_name;
        string problem = Compile.NameProblem(public_name);
        name_problem = problem.Length == 0 ? "" : $"The public name cannot be used: {problem}.";
      }
      if (name_problem.Length > 0)
      {
        return name_problem;
      }
      if (output_folder.Length == 0)
      {
        return "Choose an output folder.";
      }
      if (starting_scene.Length == 0)
      {
        return "Choose the scene the game starts in.";
      }
      return main_pipeline.Length == 0 ? "Choose the pipeline whose image reaches the window." : "";
    }

    private void StartCompile()
    {
      if (!Compile.Start(public_name, output_folder, starting_scene, main_pipeline, kind, scripts, out string error))
      {
        start_error = error;
      }
    }

    private void DrawCompile()
    {
      UIWidgets.SeparatorText("Compile");
      reason = BlockingReason();
      bool running = Compile.Running;
      UIWidgets.BeginDisabled(running || reason.Length > 0);
      if (UIWidgets.Button(running ? "Compiling..." : "Compile"))
      {
        start_error = "";
        /// a package is made from the files on disk, so a scene with edits that are only in
        ///  memory is saved first or nothing is compiled
        if (Edits.HasUnsavedChanges)
        {
          UIWidgets.OpenPopup(kUnsavedPrompt);
        }
        else
        {
          StartCompile();
        }
      }
      UIWidgets.EndDisabled();
      DrawUnsavedPrompt();

      if (running)
      {
        bool cancelling = Compile.Cancelling;
        UIWidgets.SameLine();
        UIWidgets.BeginDisabled(cancelling);
        if (UIWidgets.Button(cancelling ? "Cancelling..." : "Cancel"))
        {
          Compile.Cancel();
        }
        UIWidgets.EndDisabled();
        UIWidgets.ProgressBar(Compile.Fraction, -1f, 0f, Compile.StageLabel);
      }

      if (!running && reason.Length > 0)
      {
        UIWidgets.SameLine();
        UIWidgets.TextDisabled(reason);
      }
      if (start_error.Length > 0)
      {
        ErrorText(start_error);
      }
    }

    /// asks before a compile of a scene with edits that are not on disk: save, or no compile
    private void DrawUnsavedPrompt()
    {
      if (!UIWidgets.BeginPopupModal(kUnsavedPrompt, (int)WindowFlags.AlwaysAutoResize))
      {
        return;
      }

      UIWidgets.Text("The active scene has edits that are not saved.");
      UIWidgets.Text("A package is made from the files on disk.");
      UIWidgets.Spacing();
      if (UIWidgets.Button("Save and compile"))
      {
        UIWidgets.CloseCurrentPopup();
        if (EditorScene.Save())
        {
          StartCompile();
        }
        else
        {
          start_error = "The active scene could not be saved, so nothing was compiled. The log says why.";
        }
      }
      UIWidgets.SameLine();
      /// declining the save is declining the compile
      if (UIWidgets.Button("Cancel"))
      {
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndPopup();
    }

    private void DrawResult()
    {
      CompileResult result = Compile.Result;
      if (result == CompileResult.None)
      {
        return;
      }

      UIWidgets.SeparatorText("Result");
      if (result == CompileResult.Packaged)
      {
        UIWidgets.TextWrapped(packaged_text);
        if (UIWidgets.SmallButton("Copy path"))
        {
          UIWidgets.ClipboardText = Compile.Package;
        }
        if (Compile.WasLeftOut.Count > 0)
        {
          UIWidgets.TextWrapped(was_left_out_text);
          if (UIWidgets.BeginChild("##left-out", 0f, kListHeight, kListFlags))
          {
            Lines(Compile.WasLeftOut);
          }
          UIWidgets.EndChild();
        }
      }
      else if (result == CompileResult.Cancelled)
      {
        UIWidgets.TextWrapped("The compile was cancelled. Nothing was packaged, and the package that was there is as it was.");
      }
      else
      {
        ErrorText("The project was not packaged.");
      }

      IReadOnlyList<string> errors = Compile.Errors;
      for (int i = 0; i < errors.Count; i++)
      {
        UIWidgets.Bullet();
        ErrorText(errors[i]);
      }
      IReadOnlyList<string> warnings = Compile.Warnings;
      for (int i = 0; i < warnings.Count; i++)
      {
        UIWidgets.Bullet();
        UIWidgets.TextWrapped(warnings[i]);
      }
    }
  }
}
