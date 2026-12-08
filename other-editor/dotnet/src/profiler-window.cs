using System;
using System.Collections.Generic;
using System.IO;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// how the editor's frames are going: how many a second and how long each, where the time
  ///  of one goes, and what the engine holds and counts as it works. the numbers are the
  ///  engine's (FrameStats, EngineStats), made again about twice a second; this draws them
  [EditorWindow("profiler", Title = "Profiler", DefaultWidth = 460f, DefaultHeight = 640f)]
  public class ProfilerWindow : UIWindow
  {
    private const float kGraphHeight = 70f;
    /// a time rate further than this from 1 is said to be wrong
    private const float kTimeTolerance = 0.03f;
    private const float kMegabyte = 1024f * 1024f;
    private const string kViewPrefix = "draw.view.";
    private const string kWindowPrefix = "window.";
    private const string kJoltPrefix = "jolt.";
    private const string kJoltCallsPrefix = "jolt-calls.";
    /// ImGui's own numbers for a column that keeps its width and one that takes the rest
    private const int kColumnFixed = 1 << 4;
    private const int kColumnStretch = 1 << 3;

    /// a line of a section: what it is, what is said of it, and for a part of a frame how
    ///  much of the frame it is
    private struct Row
    {
      public string Label;
      public string Text;
      public float Share;
      /// a part of the part above it
      public bool Inner;
      /// of a section of Jolt's: how many times it ran, and its time to put them in order by
      public string Calls;
      public double Milliseconds;
    }

    private readonly float[] history = new float[FrameStats.kHistory];
    /// the rows' text, made again when the engine makes its numbers again and not each frame
    private ulong shown_revision = ulong.MaxValue;
    private float shown_frames = -1f;
    private string frames_text = "";
    private string frame_text = "";
    private string longest_text = "";
    private string gpu_text = "";
    private string engine_text = "";
    private string script_text = "";
    private string steps_text = "";
    private string playback_text = "";
    private string graph_text = "";
    private float graph_top = -1f;
    private bool time_is_kept = true;
    private readonly List<Row> parts = new();
    private readonly List<Row> physics = new();
    private readonly List<Row> drawing = new();
    private readonly List<Row> memory = new();
    private readonly List<Row> scripts = new();
    private readonly List<Row> assets = new();
    private readonly List<Row> sound = new();
    private readonly List<Row> windows = new();
    /// Jolt's own sections, longest first; there are none while its profiler is off
    private readonly List<Row> jolt = new();
    private bool jolt_is_on = false;
    /// .NET's count of every byte it has handed out, and when it was last read
    private long dotnet_allocated = 0;
    private long dotnet_ticks = 0;
    private double dotnet_rate = 0.0;
    private string chart_text = "";
    /// the engine's names by their places, which they keep: read once each
    private readonly List<string> names = new();

    protected override void OnRenderBody()
    {
      /// the engine's numbers change about twice a second: so does the text
      ulong revision = EngineStats.Revision;
      float frames = FrameStats.FramesPerSecond;
      if (revision != shown_revision || frames != shown_frames)
      {
        shown_revision = revision;
        shown_frames = frames;
        Refresh();
      }

      if (UIWidgets.CollapsingHeader("Frames###profiler-frames", TreeNodeFlags.DefaultOpen))
      {
        Widgets.PropertyDisplay("Frames a second", frames_text);
        Widgets.PropertyDisplay("Each frame", frame_text);
        Widgets.PropertyDisplay("The longest", longest_text);
        Widgets.PropertyDisplay("The GPU's part", gpu_text);
        DrawGraph();
      }

      if (UIWidgets.CollapsingHeader("Where a frame goes###profiler-parts", TreeNodeFlags.DefaultOpen))
      {
        DrawParts();
      }

      if (UIWidgets.CollapsingHeader("Time###profiler-time", TreeNodeFlags.DefaultOpen))
      {
        Widgets.PropertyDisplay("Scene", playback_text);
        Widgets.PropertyDisplay("Told to the scene", engine_text);
        if (time_is_kept)
        {
          Widgets.PropertyDisplay("Told to scripts", script_text);
        }
        else
        {
          Widgets.PropertyDisplay("Told to scripts", script_text, Theme.Color("core.friendly_error_red"));
        }
        Widgets.PropertyDisplay("Fixed steps", steps_text);
      }

      if (DrawSection("Physics###profiler-physics", physics, TreeNodeFlags.DefaultOpen))
      {
        DrawJolt();
      }
      DrawSection("Drawing###profiler-drawing", drawing, TreeNodeFlags.DefaultOpen);
      DrawSection("Memory###profiler-memory", memory, TreeNodeFlags.None);
      DrawSection("Scene and scripts###profiler-scripts", scripts, TreeNodeFlags.None);
      DrawSection("Assets###profiler-assets", assets, TreeNodeFlags.None);
      DrawSection("Sound###profiler-sound", sound, TreeNodeFlags.None);
      DrawSection("The editor's windows###profiler-windows", windows, TreeNodeFlags.None);
    }

    /// whether the section is open
    private static bool DrawSection(string header, List<Row> rows, TreeNodeFlags flags)
    {
      if (!UIWidgets.CollapsingHeader(header, flags))
      {
        return false;
      }
      for (int i = 0; i < rows.Count; i++)
      {
        Widgets.PropertyDisplay(rows[i].Label, rows[i].Text);
      }
      return true;
    }

    /// Jolt's own sections under the Physics rows, and the button for its chart
    private void DrawJolt()
    {
      if (!jolt_is_on)
      {
        UIWidgets.TextDisabled("Jolt's own sections: set physics.jolt-profiler in the config");
        return;
      }
      if (UIWidgets.Button("Write Jolt's chart###profiler-jolt-chart"))
      {
        chart_text = EngineStats.WritePhysicsChart() ? $"after the next step: {Path.GetFullPath(EngineStats.kPhysicsChartFile)}" : "Jolt's profiler is off";
      }
      if (chart_text.Length > 0)
      {
        UIWidgets.TextWrapped(chart_text);
      }
      if (!UIWidgets.CollapsingHeader($"Jolt's sections ({jolt.Count})###profiler-jolt", TreeNodeFlags.DefaultOpen))
      {
        return;
      }
      UIWidgets.TextDisabled("each with what it calls, over all of Jolt's threads, a frame");
      if (!UIWidgets.BeginTable("###profiler-jolt-table", 3))
      {
        return;
      }
      UIWidgets.TableSetupColumn("section", kColumnStretch);
      UIWidgets.TableSetupColumn("time", kColumnFixed, 80f);
      UIWidgets.TableSetupColumn("calls", kColumnFixed, 70f);
      for (int i = 0; i < jolt.Count; i++)
      {
        UIWidgets.TableNextRow();
        UIWidgets.TableNextColumn();
        UIWidgets.Text(jolt[i].Label);
        UIWidgets.TableNextColumn();
        UIWidgets.Text(jolt[i].Text);
        UIWidgets.TableNextColumn();
        UIWidgets.Text(jolt[i].Calls);
      }
      UIWidgets.EndTable();
    }

    /// the parts of a frame, each with a bar as long as its share of the frame
    private void DrawParts()
    {
      if (!UIWidgets.BeginTable("###profiler-parts-table", 3))
      {
        return;
      }
      UIWidgets.TableSetupColumn("part", kColumnFixed, 210f);
      UIWidgets.TableSetupColumn("time", kColumnFixed, 80f);
      UIWidgets.TableSetupColumn("share", kColumnStretch);
      Vec4 muted = Theme.Color("core.text_muted");
      for (int i = 0; i < parts.Count; i++)
      {
        Row row = parts[i];
        UIWidgets.TableNextRow();
        UIWidgets.TableNextColumn();
        if (row.Inner)
        {
          UIWidgets.TextColored(muted, row.Label);
        }
        else
        {
          UIWidgets.Text(row.Label);
        }
        UIWidgets.TableNextColumn();
        UIWidgets.Text(row.Text);
        UIWidgets.TableNextColumn();
        UIWidgets.ProgressBar(row.Share, -1f, 12f, " ");
      }
      UIWidgets.EndTable();
    }

    private static double Stat(string name)
    {
      return EngineStats.Value(name);
    }

    private static Row Line(string label, string text)
    {
      return new Row { Label = label, Text = text };
    }

    private static string Megabytes(double bytes)
    {
      return $"{bytes / kMegabyte:F1} MB";
    }

    private void Part(string label, double milliseconds, float frame_ms, bool inner)
    {
      parts.Add(new Row
      {
        Label = inner ? "  " + label : label,
        Text = $"{milliseconds:F2} ms",
        Share = frame_ms > 0f ? Math.Clamp((float)milliseconds / frame_ms, 0f, 1f) : 0f,
        Inner = inner,
      });
    }

    private void Refresh()
    {
      float frame_ms = FrameStats.FrameMilliseconds;
      frames_text = $"{FrameStats.FramesPerSecond:F1}";
      frame_text = $"{frame_ms:F2} ms";
      longest_text = $"{FrameStats.LongestFrameMilliseconds:F2} ms";
      double gpu = Stat("draw.gpu");
      gpu_text = gpu > 0.0 ? $"{gpu:F2} ms" : "not measured";

      float engine = FrameStats.EngineSecondsPerSecond;
      float script = FrameStats.ScriptSecondsPerSecond;
      time_is_kept = MathF.Abs(script - engine) <= kTimeTolerance;
      engine_text = $"{engine:F3} s a second";
      script_text = time_is_kept ? $"{script:F3} s a second" : $"{script:F3} s a second: scripts run {script / MathF.Max(engine, 0.001f):F2} times too fast";
      steps_text = $"{FrameStats.FixedStepsPerSecond:F1} a second";
      playback_text = Playback.State.ToString();

      /// the names there are now: a view or a window has its own, and comes when it is first drawn
      for (int i = names.Count; i < EngineStats.Count; i++)
      {
        names.Add(EngineStats.NameAt(i));
      }

      RefreshParts(frame_ms);

      double steps = Stat("physics.steps");
      double step_ms = Stat("scene.physics");
      physics.Clear();
      physics.Add(Line("Bodies", $"{Stat("physics.bodies"):F0}"));
      physics.Add(Line("Awake", $"{Stat("physics.bodies-awake"):F0}"));
      physics.Add(Line("Contacts, last step", $"{Stat("physics.contacts"):F0}"));
      physics.Add(Line("Steps a frame", $"{steps:F2}"));
      physics.Add(Line("Each step", steps > 0.0 ? $"{step_ms / steps:F3} ms" : "none taken"));
      physics.Add(Line("Worker threads", $"{Stat("physics.worker-threads"):F0}"));
      RefreshJolt();

      drawing.Clear();
      drawing.Add(Line("Views drawn a frame", $"{Stat("draw.views-drawn"):F1}"));
      drawing.Add(Line("Draws the scene makes", $"{Stat("draw.scene-draws"):F0}"));
      drawing.Add(Line("Draw calls, every pass", $"{Stat("draw.calls"):F0}"));
      drawing.Add(Line("Instances gathered", $"{Stat("draw.gathered"):F0}"));
      drawing.Add(Line("In view, every view", $"{Stat("draw.in-view"):F0}"));
      drawing.Add(Line("In the sun's shadow map", $"{Stat("draw.in-shadow"):F0}"));
      drawing.Add(Line("In the lighting volume", $"{Stat("draw.in-lighting"):F0}"));
      drawing.Add(Line("Instances drawn, every pass", $"{Stat("draw.instances"):F0}"));
      drawing.Add(Line("Triangles drawn, every pass", $"{Stat("draw.triangles"):N0}"));
      drawing.Add(Line("At a coarser level, every view", $"{Stat("draw.coarser"):F0}"));
      drawing.Add(Line("Hidden for their size, every view", $"{Stat("draw.hidden"):F0}"));
      drawing.Add(Line("Lights", $"{Stat("draw.lights"):F0}"));
      drawing.Add(Line("Game UI canvases", $"{Stat("ui.canvases"):F0} of {Stat("ui.elements"):F0} elements"));

      memory.Clear();
      memory.Add(Line("The arena, in use", Megabytes(Stat("memory.bytes-used"))));
      memory.Add(Line("Allocations, live", $"{Stat("memory.allocations-live"):N0}"));
      memory.Add(Line("Taken from the system", $"{Stat("memory.large-allocations"):N0}, {Megabytes(Stat("memory.large-bytes"))}"));
      memory.Add(Line("Allocated a frame", $"{Stat("memory.allocations-a-frame"):N0}, {Stat("memory.bytes-a-frame") / 1024.0:F1} KB"));
      /// a total since the program started: it only ever grows, and is not memory in use
      memory.Add(Line("Allocated since the start", $"{Stat("memory.allocations-made"):N0}, {Megabytes(Stat("memory.bytes-asked"))}"));

      scripts.Clear();
      scripts.Add(Line("Objects", $"{Stat("scene.objects"):N0}"));
      scripts.Add(Line("Behavior calls a frame", $"{Stat("scripts.calls"):N0}"));
      scripts.Add(Line("Managed objects held", $"{Stat("scripts.managed-objects"):N0}"));
      scripts.Add(Line("VM instructions a frame", $"{Stat("vm.instructions"):N0}"));
      /// .NET's memory in use rises until it collects and then falls: what it allocates a
      ///  second says how fast, and is what a script's own garbage shows up in
      long allocated = GC.GetTotalAllocatedBytes(false);
      long ticks = Environment.TickCount64;
      if (ticks - dotnet_ticks >= 400)
      {
        dotnet_rate = dotnet_ticks == 0 ? 0.0 : (allocated - dotnet_allocated) * 1000.0 / (ticks - dotnet_ticks);
        dotnet_allocated = allocated;
        dotnet_ticks = ticks;
      }
      scripts.Add(Line(".NET memory in use", Megabytes(GC.GetTotalMemory(false))));
      scripts.Add(Line(".NET allocated a second", $"{dotnet_rate / 1024.0:F0} KB"));
      scripts.Add(Line(".NET collections", $"{GC.CollectionCount(0)} / {GC.CollectionCount(1)} / {GC.CollectionCount(2)} (gen 0 / 1 / 2)"));
      scripts.Add(Line(".NET paused, in all", $"{GC.GetTotalPauseDuration().TotalMilliseconds:F0} ms"));

      assets.Clear();
      assets.Add(Line("Loaded", $"{Stat("assets.loaded"):N0}"));
      assets.Add(Line("Loading", $"{Stat("assets.loading"):N0}"));
      assets.Add(Line("Could not be loaded", $"{Stat("assets.failed"):N0}"));
      assets.Add(Line("Unloads waiting", $"{Stat("assets.unloads-waiting"):N0}"));

      sound.Clear();
      sound.Add(Line("Voices playing", $"{Stat("sound.voices-live"):N0}"));
      sound.Add(Line("Voices held", $"{Stat("sound.voices-held"):N0}"));

      /// every window a script draws that was drawn since the numbers were last made
      windows.Clear();
      for (int i = 0; i < names.Count; i++)
      {
        if (names[i].StartsWith(kWindowPrefix, StringComparison.Ordinal))
        {
          double milliseconds = EngineStats.ValueAt(i);
          if (milliseconds > 0.0)
          {
            windows.Add(Line(names[i].Substring(kWindowPrefix.Length), $"{milliseconds * 1000.0:F0} us"));
          }
        }
      }
    }

    /// Jolt's sections that ran since the numbers were last made, longest first
    private void RefreshJolt()
    {
      jolt_is_on = Stat("physics.jolt-profiler") > 0.0;
      jolt.Clear();
      if (!jolt_is_on)
      {
        return;
      }
      for (int i = 0; i < names.Count; i++)
      {
        if (!names[i].StartsWith(kJoltPrefix, StringComparison.Ordinal))
        {
          continue;
        }
        double milliseconds = EngineStats.ValueAt(i);
        if (milliseconds <= 0.0)
        {
          continue;
        }
        /// Jolt names a function with its namespace, which every one of them has
        string section = names[i].Substring(kJoltPrefix.Length);
        jolt.Add(new Row
        {
          Label = section.StartsWith("JPH::", StringComparison.Ordinal) ? section.Substring(5) : section,
          Text = $"{milliseconds:F3} ms",
          Calls = $"{Stat(kJoltCallsPrefix + section):F1}",
          Milliseconds = milliseconds,
        });
      }
      jolt.Sort((a, b) => b.Milliseconds.CompareTo(a.Milliseconds));
    }

    private void RefreshParts(float frame_ms)
    {
      parts.Clear();

      double update = FrameStats.UpdateMilliseconds;
      double csharp = Stat("scene.scripts-csharp");
      double lua = Stat("scene.scripts-lua");
      double bodies = Stat("scene.physics");
      double animation = Stat("scene.animation");
      double scene = Stat("system.scene");
      double assets_ms = Stat("system.assets");
      double vm = Stat("system.vm");
      double audio = Stat("system.audio");
      double input = Stat("system.input") + Stat("system.events");
      double driver = Stat("update.driver");
      double others = Stat("system.network") + Stat("system.jobs") + Stat("system.scripting") + Stat("system.rendering") + Stat("system.project") + Stat("system.plugins");
      Part("Update", update, frame_ms, false);
      Part("Scripts, C#", csharp, frame_ms, true);
      Part("Scripts, Lua", lua, frame_ms, true);
      Part("Physics", bodies, frame_ms, true);
      Part("Animation", animation, frame_ms, true);
      Part("The rest of the scene", Math.Max(0.0, scene - csharp - lua - bodies - animation), frame_ms, true);
      Part("Assets", assets_ms, frame_ms, true);
      Part("The command VM", vm, frame_ms, true);
      Part("Sound", audio, frame_ms, true);
      Part("Input and events", input, frame_ms, true);
      Part("The other systems", others, frame_ms, true);
      Part("The driver's own", driver, frame_ms, true);

      double render = FrameStats.RenderMilliseconds;
      double prepare = Stat("draw.prepare");
      double game_ui = Stat("draw.game-ui");
      double views = Stat("draw.views");
      double ui = Stat("draw.windows");
      double present = Stat("draw.present");
      Part("Drawing", render, frame_ms, false);
      Part("Making the scene ready", prepare, frame_ms, true);
      Part("The game UI", game_ui, frame_ms, true);
      bool by_view = false;
      for (int i = 0; i < names.Count; i++)
      {
        if (names[i].StartsWith(kViewPrefix, StringComparison.Ordinal))
        {
          double milliseconds = EngineStats.ValueAt(i);
          if (milliseconds > 0.0)
          {
            /// a view's name is its own and its pipeline's: its own is enough to know it by
            string view = names[i].Substring(kViewPrefix.Length);
            int colon = view.IndexOf(':');
            Part($"View '{(colon < 0 ? view : view.Substring(0, colon))}'", milliseconds, frame_ms, true);
            by_view = true;
          }
        }
      }
      if (!by_view)
      {
        Part("The scene", views, frame_ms, true);
      }
      Part("The windows", ui, frame_ms, true);
      Part("Showing the frame", present, frame_ms, true);
      Part("The rest of drawing", Math.Max(0.0, render - prepare - game_ui - views - ui - present), frame_ms, true);

      Part("Held by the limit", FrameStats.WaitMilliseconds, frame_ms, false);
    }

    /// the last frames' lengths as a line, with what the top and bottom of it are
    private void DrawGraph()
    {
      int count = FrameStats.History(history);
      Vec2 at = UIWidgets.CursorScreenPos;
      float width = UIWidgets.GetContentRegionAvail().X;
      Vec2 end = new Vec2(at.X + width, at.Y + kGraphHeight);
      DrawList.RectFilled(at, end, Theme.Color("core.field"), 2f);

      float top = 1f;
      for (int i = 0; i < count; i++)
      {
        top = MathF.Max(top, history[i]);
      }
      if (count > 1)
      {
        Vec4 line = Theme.Color("core.accent");
        float step = width / (FrameStats.kHistory - 1);
        float scale = (kGraphHeight - 6f) / top;
        Vec2 from = new Vec2(at.X, end.Y - 3f - history[0] * scale);
        for (int i = 1; i < count; i++)
        {
          Vec2 to = new Vec2(at.X + i * step, end.Y - 3f - history[i] * scale);
          DrawList.Line(from, to, line, 1.2f);
          from = to;
        }
      }
      UIWidgets.Dummy(width, kGraphHeight);

      /// said again only when the tallest frame of the graph is another number
      if (top != graph_top)
      {
        graph_top = top;
        graph_text = $"the last {FrameStats.kHistory} frames, up to {top:F1} ms";
      }
      UIWidgets.TextDisabled(graph_text);
    }
  }
}
