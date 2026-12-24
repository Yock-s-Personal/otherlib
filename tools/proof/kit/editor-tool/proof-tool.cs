using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

using Other;
using Other.Core;
using Other.Editor;
using Other.UI;

namespace Other.Proof
{
  /// the tool again as a window, for a proof that closes the Scene View: a tool of the
  ///  Scene View is not run while that is closed. open only when the proof's config says so
  [EditorWindow("proof-window", Title = "Proof", DefaultWidth = 160f, DefaultHeight = 40f)]
  public class ProofWindow : UIWindow
  {
    protected override void OnRenderBody()
    {
      ProofTool.Poll();
    }
  }

  /// what a proof drives the editor with. the proof writes one line to a file, a number
  ///  and a command; the tool does it and answers in the log under the same number. it is
  ///  in an editor only when a proof's own config names it
  [SceneTool("proof-tool", Always = true, Order = -10)]
  public class ProofTool : SceneTool
  {
    private const string kSays = "proof-tool: ";

    private static readonly string ask_file = Environment.GetEnvironmentVariable("OTHER_PROOF_ASK") ?? "";
    private static string last = "";
    private static bool ready;

    public override void OnSceneView()
    {
      Poll();
    }

    /// what is asked is done once, whoever of the tool and the window sees it first
    public static void Poll()
    {
      if (ask_file.Length == 0)
      {
        return;
      }
      if (!ready)
      {
        if (SceneView.SceneName.Length == 0)
        {
          return;
        }
        ready = true;
        Logger.Log($"{kSays}ready");
      }

      /// the file cannot be read while the proof writes it: it is read the next frame
      string asked = last;
      try
      {
        asked = File.Exists(ask_file) ? File.ReadAllText(ask_file).Trim() : "";
      }
      catch (IOException)
      {
      }
      if (asked == last)
      {
        return;
      }
      last = asked;
      string[] parts = asked.Split(' ', 3);
      if (parts.Length < 2)
      {
        return;
      }
      Logger.Log($"{kSays}{parts[0]} {Answer(parts[1], parts.Length > 2 ? parts[2] : "")}");
    }

    private static string Answer(string command, string rest)
    {
      switch (command)
      {
        case "select":
        {
          /// no name: nothing is selected
          SceneObject? found = rest.Length > 0 ? SceneObject.Find(rest) : null;
          if (found == null)
          {
            Selection.Clear();
          }
          else
          {
            Selection.Set(found);
          }
          return $"selected {Selection.Count}";
        }

        case "focus":
          return $"focused {SceneViewport.FocusOnSelection()}";

        case "look":
        {
          string[] way = rest.Split(' ', StringSplitOptions.RemoveEmptyEntries);
          if (way.Length != 3)
          {
            return "look takes three numbers";
          }
          SceneViewport.LookAlong(new Vec3(Number(way[0]), Number(way[1]), Number(way[2])));
          return "looking";
        }

        case "play":
          Playback.Play();
          return "asked to play";

        case "stop":
          Playback.Stop();
          return "asked to stop";

        case "save":
          return $"saved {EditorScene.Save()}";

        case "state":
        {
          Vec3 eye = SceneViewport.CameraPosition;
          Vec2 at = SceneViewport.Position;
          Vec2 size = SceneViewport.Size;
          return $"playback={Playback.State} scene={SceneView.SceneName} scene-view-shown={SceneViewport.Shown}"
                 + $" scene-view={Plain(at.X)},{Plain(at.Y)},{Plain(size.X)},{Plain(size.Y)} eye={Plain(eye.X)},{Plain(eye.Y)},{Plain(eye.Z)}";
        }

        case "stats":
          return Stats(rest.Split(',', StringSplitOptions.RemoveEmptyEntries));

        case "frame":
          return Frame(rest.Split(',', StringSplitOptions.RemoveEmptyEntries));

        case "memory":
        {
          /// what .NET holds, in bytes: in use, committed, and its collections so far
          return $"memory dotnet={GC.GetTotalMemory(false)} committed={GC.GetGCMemoryInfo().TotalCommittedBytes}"
                 + $" collections={GC.CollectionCount(0)}/{GC.CollectionCount(1)}/{GC.CollectionCount(2)}";
        }

        case "scene":
        {
          bool found = false;
          foreach (ProjectScene scene in ProjectScenes.All)
          {
            if (scene.Name == rest)
            {
              ProjectScenes.Activate(scene);
              found = true;
            }
          }
          return $"scene {found}";
        }

        case "open":
          return $"opened {Windows.Open(rest)}";

        case "close":
          return $"closed {Windows.Close(rest)}";

        case "surface-graph":
          return $"surface-graph open={SurfaceGraphEdit.IsOpen} file={(SurfaceGraphEdit.IsOpen ? Path.GetFileName(SurfaceGraphEdit.File) : "none")}";

        case "compile":
        {
          /// what the Compile window shows, which is read while that window is open
          var left_out = new List<string>(Compile.LeftOut);
          int shown = Math.Min(left_out.Count, 8);
          return $"compile left-out={left_out.Count} first={string.Join('|', left_out.GetRange(0, shown))} keep={string.Join('|', Compile.Keep)} problems={Compile.Problems.Count}";
        }

        case "grid":
          SceneViewport.GridShown = rest == "on";
          return $"grid {SceneViewport.GridShown}";

        case "orbit":
        {
          string[] by = rest.Split(' ', StringSplitOptions.RemoveEmptyEntries);
          if (by.Length != 2)
          {
            return "orbit takes two numbers";
          }
          SceneViewport.Orbit(Number(by[0]), Number(by[1]));
          return "turned";
        }

        case "move":
        {
          /// an edit as a window of the editor makes one: it can be undone
          string[] to = rest.Split(' ', StringSplitOptions.RemoveEmptyEntries);
          SceneObject? moved = to.Length == 4 ? SceneObject.Find(to[0]) : null;
          if (moved == null)
          {
            return "moved False";
          }
          using (Edits.Begin($"Proof: Move {to[0]}"))
          {
            moved.Transform.Position = new Vec3(Number(to[1]), Number(to[2]), Number(to[3]));
          }
          return "moved True";
        }

        case "add":
        {
          string[] named = rest.Split(' ', StringSplitOptions.RemoveEmptyEntries);
          SceneObject? under = named.Length > 1 ? SceneObject.Find(named[1]) : null;
          if (named.Length == 0 || (named.Length > 1 && under == null))
          {
            return "added False";
          }
          using (Edits.Begin($"Proof: Add {named[0]}"))
          {
            SceneObject.Create(named[0], under);
          }
          return "added True";
        }

        case "undo":
        {
          string name = Edits.UndoName;
          Edits.Undo();
          return $"undid '{name}'";
        }

        case "redo":
          Edits.Redo();
          return "redid";

        case "mesh":
        {
          SceneObject? found = SceneObject.Find(rest);
          if (found == null || !found.HasComponent<RenderComponent>())
          {
            return "mesh none";
          }
          RenderComponent render = found.GetComponent<RenderComponent>();
          return $"mesh asset={render.ModelAssetId} vertices={render.Model?.VertexCount ?? 0}";
        }

        default:
          return $"unknown command '{command}'";
      }
    }

    /// the engine's numbers whose names begin with one of the given starts
    private static string Stats(string[] starts)
    {
      var said = new StringBuilder("stats");
      int count = EngineStats.Count;
      for (int i = 0; i < count; ++i)
      {
        string name = EngineStats.NameAt(i);
        if (Array.Exists(starts, start => name.StartsWith(start)))
        {
          said.Append(' ').Append(name).Append('=').Append(EngineStats.ValueAt(i).ToString("0.00", CultureInfo.InvariantCulture));
        }
      }
      return said.ToString();
    }

    /// the engine's own count of its frames, and what each of the named windows took to draw
    private static string Frame(string[] windows)
    {
      CultureInfo plain = CultureInfo.InvariantCulture;
      var said = new StringBuilder(string.Format(plain, "frame fps={0:F1} ms={1:F3} longest={2:F3} update={3:F3} render={4:F3} wait={5:F3} scene-time={6:F3} script-time={7:F3} steps={8:F1} objects={9}",
        FrameStats.FramesPerSecond, FrameStats.FrameMilliseconds, FrameStats.LongestFrameMilliseconds, FrameStats.UpdateMilliseconds, FrameStats.RenderMilliseconds, FrameStats.WaitMilliseconds,
        FrameStats.EngineSecondsPerSecond, FrameStats.ScriptSecondsPerSecond, FrameStats.FixedStepsPerSecond, Scene.GetObjectCount()));
      foreach (string window in windows)
      {
        if (Windows.IsOpen(window))
        {
          said.Append(string.Format(plain, " {0}={1:F0}", window, Windows.LastDrawMicroseconds(window)));
        }
      }
      return said.ToString();
    }

    private static float Number(string text)
    {
      return float.Parse(text, CultureInfo.InvariantCulture);
    }

    private static string Plain(float value)
    {
      return value.ToString("0.0", CultureInfo.InvariantCulture);
    }
  }
}
