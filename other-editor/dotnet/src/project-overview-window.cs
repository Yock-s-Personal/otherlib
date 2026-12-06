using System;
using System.Collections.Generic;
using System.IO;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// project metadata, the state of the project's C# scripts and a way to rebuild them
  /// \todo frame and render timings once the profiler exposes data the editor can read
  [EditorWindow("project-overview", Title = "Project", DefaultWidth = 520f, DefaultHeight = 620f)]
  public class ProjectOverviewWindow : UIWindow
  {
    private const float kDetailListHeight = 160f;
    private const ChildFlags kDetailListFlags = ChildFlags.Borders | ChildFlags.ResizeY;
    private static readonly Vec4 kErrorRed = new Vec4(230f / 255f, 51f / 255f, 51f / 255f, 1f);

    /// text made from the project, made again only when the project changes
    private bool read;
    private ulong shown_revision;
    private string scenes_text = "0";
    private string notice_text = "";
    private readonly List<string> detail_lines = new();

    /// what could not be loaded, made again only when it changes
    private bool recovery_read;
    private ulong shown_recovery;
    private readonly List<LoadProblem> load_problems = new();
    private readonly List<string> load_problem_lines = new();
    private readonly List<FailedAsset> failed_assets = new();
    /// each as it is written from the project's folder, and with its kind after it
    private readonly List<string> failed_asset_shown = new();
    private readonly List<string> failed_asset_lines = new();
    private bool any_dropped_scene;
    /// why the last scene that was tried again was not put back
    private string retry_refusal = "";

    protected override void OnRenderBody()
    {
      if (!Project.IsOpen)
      {
        UIWidgets.TextDisabled("No project is open.");
        return;
      }

      if (!read || Project.Revision != shown_revision)
      {
        read = true;
        shown_revision = Project.Revision;
        RefreshText();
      }

      if (!recovery_read || LoadRecovery.Revision != shown_recovery)
      {
        recovery_read = true;
        shown_recovery = LoadRecovery.Revision;
        RefreshRecovery();
      }

      RenderMetadata();
      RenderScripts();
      TypeNamesList.Render();
      RenderLoadErrors();
      RenderFailedAssets();
    }

    private static string StateLabel(ProjectState state)
    {
      switch (state)
      {
        case ProjectState.Empty: return "Empty";
        case ProjectState.Loading: return "Loading";
        case ProjectState.Loaded: return "Loaded";
        case ProjectState.LoadFailed: return "Load failed";
        case ProjectState.Unloading: return "Unloading";
        default: return "Unknown";
      }
    }

    private void RenderMetadata()
    {
      UIWidgets.SeparatorText("Project");
      Widgets.PropertyDisplay("Name", Project.Name);
      Widgets.PropertyDisplay("Version", Project.Version);
      Widgets.PropertyDisplay("Author", Project.Author);
      Widgets.PropertyDisplay("Description", Project.Description);
      if (Project.File.Length > 0)
      {
        Widgets.PropertyDisplay("File", Project.File);
      }
      Widgets.PropertyDisplay("State", StateLabel(Project.State));
      Widgets.PropertyDisplay("Scenes", scenes_text);

      /// a dropped starting scene leaves none: nothing is activated until the user picks one
      if (Project.StartingScene.Length > 0)
      {
        Widgets.PropertyDisplay("Start scene", Project.StartingScene);
      }
      else
      {
        Widgets.PropertyDisplay("Start scene", "none", kErrorRed);
      }

      /// the file changed on disk and the open project could not take all of it
      if (!ProjectFile.HasNotice)
      {
        return;
      }
      UIWidgets.PushStyleColor(StyleColor.Text, kErrorRed);
      UIWidgets.TextWrapped(notice_text);
      UIWidgets.PopStyleColor();
    }

    private void RenderScripts()
    {
      UIWidgets.SeparatorText("C# Scripts");

      ScriptFailure? failure = ProjectScripts.Failure;
      string csproj = ProjectScripts.ProjectPath;
      if (csproj.Length == 0 && failure == null)
      {
        UIWidgets.TextDisabled("This project has no C# project.");
        return;
      }

      bool building = ProjectScripts.Building;
      bool mounted = ProjectScripts.Loaded;
      Widgets.PropertyDisplay("Project", csproj);

      if (building)
      {
        Widgets.PropertyDisplay("Status", "Building...");
      }
      else if (failure != null && mounted)
      {
        /// a rebuild failed after load: the assembly from the last good build is still running
        Widgets.PropertyDisplay("Status", "Build failed, running the last good build", kErrorRed);
      }
      else if (failure != null)
      {
        Widgets.PropertyDisplay("Status", "Not loaded", kErrorRed);
      }
      else if (mounted)
      {
        Widgets.PropertyDisplay("Status", "Loaded");
      }
      else
      {
        Widgets.PropertyDisplay("Status", "Not loaded");
      }

      bool can_rebuild = !building && Project.State == ProjectState.Loaded && (failure == null || failure.CanRetry);
      UIWidgets.BeginDisabled(!can_rebuild);
      if (UIWidgets.Button(failure != null ? "Retry build" : "Rebuild"))
      {
        ProjectScripts.RequestRebuild();
      }
      UIWidgets.EndDisabled();

      if (failure == null)
      {
        return;
      }

      UIWidgets.PushStyleColor(StyleColor.Text, kErrorRed);
      UIWidgets.TextWrapped(failure.Reason);
      UIWidgets.PopStyleColor();
      if (!failure.CanRetry)
      {
        UIWidgets.TextWrapped("Restore the file and reopen the project.");
        return;
      }

      if (detail_lines.Count == 0)
      {
        UIWidgets.TextDisabled("Nothing more was captured. The editor log has the full output.");
        return;
      }

      if (UIWidgets.SmallButton("Copy"))
      {
        UIWidgets.ClipboardText = failure.Details;
      }
      if (UIWidgets.BeginChild("##script-failure-details", 0f, kDetailListHeight, kDetailListFlags))
      {
        foreach (string line in detail_lines)
        {
          UIWidgets.TextWrapped(line);
        }
      }
      UIWidgets.EndChild();
    }

    private void RenderLoadErrors()
    {
      if (load_problems.Count == 0)
      {
        retry_refusal = "";
        return;
      }

      UIWidgets.SeparatorText("Load Errors");
      /// a scene tried again leaves the list as it is put back, so nothing is tried
      ///  while the list is gone through
      string? try_again = null;
      bool try_all = false;
      bool can_try = Project.State == ProjectState.Loaded;
      UIWidgets.BeginDisabled(!can_try);
      if (any_dropped_scene && UIWidgets.Button("Try All Again###project-try-all-scenes"))
      {
        try_all = true;
      }
      for (int i = 0; i < load_problems.Count; ++i)
      {
        LoadProblem problem = load_problems[i];
        if (problem.IsDroppedScene)
        {
          if (UIWidgets.SmallButton($"Try Again###project-try-scene:{problem.Subject}"))
          {
            try_again = problem.Subject;
          }
          UIWidgets.SameLine();
        }
        else
        {
          UIWidgets.Bullet();
        }
        UIWidgets.TextWrapped(load_problem_lines[i]);
      }
      UIWidgets.EndDisabled();

      if (retry_refusal.Length > 0)
      {
        UIWidgets.PushStyleColor(StyleColor.Text, kErrorRed);
        UIWidgets.TextWrapped(retry_refusal);
        UIWidgets.PopStyleColor();
      }

      if (try_all)
      {
        retry_refusal = "";
        foreach (DroppedScene scene in new List<DroppedScene>(LoadRecovery.DroppedScenes))
        {
          TryScene(scene.Name);
        }
      }
      else if (try_again != null)
      {
        retry_refusal = "";
        TryScene(try_again);
      }
    }

    private void TryScene(string name)
    {
      if (!LoadRecovery.TryScene(name, out string error))
      {
        string line = $"'{name}' was not tried again: {error}.";
        retry_refusal = retry_refusal.Length == 0 ? line : retry_refusal + "\n" + line;
      }
    }

    private void RenderFailedAssets()
    {
      if (failed_assets.Count == 0)
      {
        return;
      }

      UIWidgets.SeparatorText("Assets that could not be loaded");
      string? load_again = null;
      for (int i = 0; i < failed_assets.Count; ++i)
      {
        if (UIWidgets.SmallButton($"Load Again###project-load-again:{failed_asset_shown[i]}"))
        {
          load_again = failed_assets[i].File;
        }
        UIWidgets.SameLine();
        UIWidgets.TextWrapped(failed_asset_lines[i]);
      }
      if (load_again != null)
      {
        LoadRecovery.LoadAgain(load_again);
      }
    }

    private void RefreshRecovery()
    {
      load_problems.Clear();
      load_problem_lines.Clear();
      any_dropped_scene = false;
      foreach (LoadProblem problem in LoadRecovery.Problems)
      {
        load_problems.Add(problem);
        any_dropped_scene |= problem.IsDroppedScene;
        string about = problem.Kind switch
        {
          LoadErrorKind.Scene => $"Scene '{problem.Subject}'",
          LoadErrorKind.ScriptProject => $"Script project '{problem.Subject}'",
          _ => "Scene graph",
        };
        load_problem_lines.Add($"{about}: {problem.Message}");
      }

      failed_assets.Clear();
      failed_asset_shown.Clear();
      failed_asset_lines.Clear();
      string project_dir = ProjectDirectory(Project.File);
      foreach (FailedAsset asset in LoadRecovery.FailedAssets)
      {
        string shown = InProject(asset.File, project_dir);
        failed_assets.Add(asset);
        failed_asset_shown.Add(shown);
        failed_asset_lines.Add($"{shown} ({asset.Kind})");
      }
    }

    /// a file as it is written from the project's folder, where it is in it
    private static string InProject(string file, string project_dir)
    {
      string as_written = file.Replace('/', Path.DirectorySeparatorChar);
      if (project_dir.Length > 0 && as_written.StartsWith(project_dir, StringComparison.OrdinalIgnoreCase))
      {
        return as_written.Substring(project_dir.Length).Replace(Path.DirectorySeparatorChar, '/');
      }
      return file;
    }

    private void RefreshText()
    {
      scenes_text = Project.SceneCount.ToString();

      notice_text = "";
      if (ProjectFile.HasNotice)
      {
        notice_text = ProjectFile.NoticeError.Length > 0
          ? $"The project file changed on disk and was not read: {ProjectFile.NoticeError}"
          : $"The project file changed on disk. Open the project again to apply: {string.Join(", ", ProjectFile.NoticeNeedsReopen)}.";
      }

      detail_lines.Clear();
      ScriptFailure? failure = ProjectScripts.Failure;
      if (failure == null)
      {
        return;
      }

      string project_dir = ProjectDirectory(failure.ProjectPath);
      foreach (string raw in failure.Details.Split('\n'))
      {
        string tidy = TidyBuildLine(raw.AsSpan().TrimEnd('\r'), project_dir);
        if (tidy.Length > 0)
        {
          detail_lines.Add(tidy);
        }
      }
    }

    /// the folder of the C# project with its closing separator, as build output spells it.
    ///  empty when the path cannot be made absolute
    private static string ProjectDirectory(string csproj)
    {
      try
      {
        string? directory = Path.GetDirectoryName(Path.GetFullPath(csproj));
        return string.IsNullOrEmpty(directory) ? "" : directory + Path.DirectorySeparatorChar;
      }
      catch (Exception)
      {
        return "";
      }
    }

    /// msbuild starts each diagnostic with its node and project number ("  1:7>"), writes the
    ///  source as an absolute path and ends with " [<csproj>]"; all three repeat on every
    ///  line and push the message itself out of a narrow panel
    private static string TidyBuildLine(ReadOnlySpan<char> line, string project_dir)
    {
      line = line.TrimStart(" \t");
      int marker = line.IndexOf('>');
      if (marker >= 0 && line.Slice(0, marker).IndexOfAnyExcept("0123456789:") < 0)
      {
        line = line.Slice(marker + 1);
      }

      if (line.EndsWith("]"))
      {
        int open = line.LastIndexOf(" [");
        if (open >= 0)
        {
          line = line.Slice(0, open);
        }
      }
      if (project_dir.Length > 0 && line.StartsWith(project_dir))
      {
        line = line.Slice(project_dir.Length);
      }
      return line.ToString();
    }
  }
}
