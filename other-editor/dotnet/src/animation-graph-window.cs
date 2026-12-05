using System;
using System.Collections.Generic;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// one animation graph, changed on a copy that is the editor's own: its states as nodes
  ///  and its transitions as links, what is selected in the panel at the side, and its
  ///  states and parameters in lists beside the canvas. the file is as it was until Save
  [EditorWindow("animation-graph-editor", Title = "Animation Graph", DefaultWidth = 1180f, DefaultHeight = 640f)]
  public class AnimationGraphWindow : UIWindow
  {
    private const float kListWidth = 250f;
    private const float kPanelWidth = 340f;
    private const float kMessageSeconds = 6f;
    /// how far to the right of the last node a state added from the list is put
    private const float kNodeStep = 220f;
    /// ImGui's "this window or any window inside it"
    private const int kThisWindowAndItsChildren = 3;

    private static readonly Vec4 kEntryHeader = new(0.16f, 0.42f, 0.24f, 1f);
    private static readonly Vec4 kAnyHeader = new(0.30f, 0.30f, 0.34f, 1f);
    private static readonly Vec4 kProblem = new(0.95f, 0.75f, 0.35f, 1f);
    /// what an object of the game that plays is at
    private static readonly Vec4 kLive = new(1f, 0.62f, 0.15f, 1f);
    private static readonly Vec4 kLiveHeader = new(0.80f, 0.42f, 0.05f, 1f);
    private static readonly Vec4 kPlainHeader = new(0.20f, 0.20f, 0.23f, 1f);
    /// the side of the preview's picture, and the degrees a dragged pixel turns it by
    private const float kPreviewSide = 200f;
    private const float kTurn = 0.6f;
    private static readonly AssetKind[] kClips = { AssetKind.Animation };
    private static readonly string[] kKindNames = { "number", "whole number", "flag", "trigger" };
    private static readonly string[] kCompareNames = { "over", "under", "is", "is not" };

    private readonly NodeCanvas canvas = new("animation-graph");
    private readonly Dictionary<ulong, string> state_of_node = new();
    private readonly Dictionary<ulong, string> state_of_pin = new();
    private readonly List<AssetEditor> editors = new();
    private readonly List<Command> commands = new();
    /// made once: a claim is made every frame
    private Action? save_claimed;

    private bool placed;
    private ulong placed_revision;
    /// a person asked for the graph to be laid out: where it puts the nodes is theirs
    private bool arrange_asked;
    private ulong seen_assets;
    private bool seen;

    /// what is typed in a field is the field's until it is left: by the field's label
    private readonly Dictionary<string, string> typed = new();
    private readonly Dictionary<string, string> typed_over = new();
    private string number_typed_in = "";
    private float number_typed;

    private string new_parameter = "";
    private AnimationParameterKind new_parameter_kind = AnimationParameterKind.Number;

    /// while a game plays and a selected object runs this graph: where it is in it.
    ///  otherwise where the preview's own play is
    private AnimationGraphLive? live;
    private bool turning;
    private Vec2 turned_from;

    private string message = "";
    private float message_left;
    private CanvasContext? context;

    protected override void OnInitialize()
    {
      canvas.SetOption(CanvasOption.OneLinkPerInput, false);
      canvas.SetOption(CanvasOption.DetachLinksFromInputs, false);
      editors.Add(AssetEditors.Register(AssetKind.AnimationGraph, "Open in the Animation Graph Window", OpenAsset));
      save_claimed = Save;

      Add("animation-graph.save", "Save the Animation Graph", Save, () => AnimationGraphEdit.IsOpen && AnimationGraphEdit.IsDirty);
      Add("animation-graph.arrange", "Arrange the Animation Graph", Arrange, () => AnimationGraphEdit.IsOpen);
      Add("animation-graph.show-all", "Show the Whole Animation Graph", () => canvas.ShowEverything(), () => AnimationGraphEdit.IsOpen);
      Add("animation-graph.add-state", "Add a State to the Animation Graph", () => AddState(null), () => AnimationGraphEdit.IsOpen);
      Add("animation-graph.remove-selected", "Remove the Selected States and Transitions", () => Remove(canvas.SelectedLinks(), canvas.SelectedNodes()),
          () => AnimationGraphEdit.IsOpen && (canvas.SelectedLinks().Count > 0 || canvas.SelectedNodes().Count > 0));
    }

    protected override void OnShutdown()
    {
      foreach (AssetEditor editor in editors)
      {
        editor.Dispose();
      }
      editors.Clear();
      foreach (Command command in commands)
      {
        command.Dispose();
      }
      commands.Clear();
    }

    private void Add(string name, string label, Action run, Func<bool> enabled)
    {
      Command? command = Commands.Add(name, label, run, enabled: enabled);
      if (command != null)
      {
        commands.Add(command);
      }
    }

    /// what a double click on a graph in the asset browser does
    private string OpenAsset(Asset asset)
    {
      string file = asset.File;
      bool same = AnimationGraphEdit.IsOpen && SameFile(AnimationGraphEdit.File, file);
      if (AnimationGraphEdit.IsOpen && AnimationGraphEdit.IsDirty && !same)
      {
        Open();
        return $"'{AnimationGraphEdit.Name}' has changes that are not saved: save them, or revert them, in the Animation Graph window first.";
      }
      if (!same)
      {
        string refusal = AnimationGraphEdit.Open(file);
        if (refusal.Length > 0)
        {
          return refusal;
        }
        placed = false;
        canvas.ClearSelection();
      }
      Open();
      return "";
    }

    private static bool SameFile(string a, string b)
    {
      return string.Equals(a.Replace('\\', '/'), b.Replace('\\', '/'), StringComparison.OrdinalIgnoreCase);
    }

    private static ulong NodeOf(string state_name) => Fnv.Hash("animation-graph-node:" + state_name);

    private static CanvasLink LinkOf(string from, string to)
    {
      return new CanvasLink(NodeCanvas.PinId(NodeOf(from.Length == 0 ? AnimationGraphEdit.AnyState : from), "out", PinDirection.Output), NodeCanvas.PinId(NodeOf(to), "in", PinDirection.Input));
    }

    protected override void OnRenderBody()
    {
      if (!AnimationGraphEdit.IsOpen)
      {
        UIWidgets.TextWrapped("No animation graph is open. Double click one in the Assets window, or make one there: right click a folder, New Animation Graph.");
        return;
      }

      /// Ctrl+Z, Ctrl+Y and Ctrl+S are the copy's while this window is the one in front
      if (UIWidgets.IsWindowFocused(kThisWindowAndItsChildren))
      {
        EditFocus.Claim(AnimationGraphEdit.History, save_claimed);
      }
      /// the file may have been written by something else: looked at when the asset
      ///  database says the disk changed, and not each frame
      ulong assets = Assets.Revision;
      if (!seen || assets != seen_assets)
      {
        seen = true;
        seen_assets = assets;
        AnimationGraphEdit.CheckDisk();
      }

      live = AnimationGraphEdit.Live;
      DrawToolbar();
      if (AnimationGraphEdit.ChangedOnDisk)
      {
        UIWidgets.TextColored(kProblem, "The file was written by something else, and this copy has changes of its own.");
        if (UIWidgets.Button("Read the File Again###animation-graph-reload"))
        {
          Say(AnimationGraphEdit.Reload());
          placed = false;
        }
        UIWidgets.SameLine();
        if (UIWidgets.Button("Keep This Copy###animation-graph-keep"))
        {
          AnimationGraphEdit.KeepCopy();
        }
      }
      UIWidgets.Separator();

      Vec2 available = UIWidgets.GetContentRegionAvail();
      float footer = UIWidgets.CalcTextSize("M").Y + 8f;
      float height = MathF.Max(120f, available.Y - footer);
      /// in a narrow window the lists and the panel give way: the graph keeps a part
      float list_width = MathF.Min(kListWidth, MathF.Max(140f, available.X * 0.22f));
      float panel_width = MathF.Min(kPanelWidth, MathF.Max(160f, available.X * 0.3f));
      float canvas_width = MathF.Max(160f, available.X - list_width - panel_width - 16f);

      if (UIWidgets.BeginChild("animation-graph-lists", list_width, height, ChildFlags.Borders))
      {
        DrawStateList();
        DrawParameters();
      }
      UIWidgets.EndChild();
      UIWidgets.SameLine();
      DrawCanvas(new Vec2(canvas_width, height));
      UIWidgets.SameLine();
      if (UIWidgets.BeginChild("animation-graph-panel", panel_width, height, ChildFlags.Borders))
      {
        DrawPanel();
      }
      UIWidgets.EndChild();

      if (message_left > 0f)
      {
        message_left -= Time.UnscaledDeltaTime;
        UIWidgets.TextColored(kProblem, message);
      }
      else if (live != null)
      {
        string who = live.IsPreview ? "Preview: it" : $"Live: '{live.Object}'";
        string whose = live.IsPreview ? "the preview's" : "its own";
        UIWidgets.TextColored(kLive, live.InTransition ? $"{who} goes from '{live.State}' to '{live.Entering}', {(int)(live.Faded * 100f)}%. The parameters' 'now' are {whose}."
                                                       : $"{who} is in '{live.State}', {(int)(live.Phase * 100f)}% through. The parameters' 'now' are {whose}.");
      }
      else
      {
        UIWidgets.TextDisabled(AnimationGraphEdit.IsDirty ? "Changed here and not saved: the file is as it was. Drag from a state's 'out' to another's 'in' to make a transition."
                                                           : "As its file has it. Drag from a state's 'out' to another's 'in' to make a transition.");
      }
    }

    private void DrawToolbar()
    {
      UIWidgets.BeginDisabled(!AnimationGraphEdit.IsDirty);
      if (UIWidgets.Button("Save###animation-graph-save"))
      {
        Save();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Revert###animation-graph-revert"))
      {
        Say(AnimationGraphEdit.Reload());
        placed = false;
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!AnimationGraphEdit.History.CanUndo);
      if (UIWidgets.Button("Undo###animation-graph-undo"))
      {
        AnimationGraphEdit.History.Undo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!AnimationGraphEdit.History.CanRedo);
      if (UIWidgets.Button("Redo###animation-graph-redo"))
      {
        AnimationGraphEdit.History.Redo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      if (UIWidgets.Button("Arrange###animation-graph-arrange"))
      {
        Arrange();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Show All###animation-graph-show-all"))
      {
        canvas.ShowEverything();
      }
      UIWidgets.SameLine();
      UIWidgets.Text(System.IO.Path.GetFileName(AnimationGraphEdit.File) + (AnimationGraphEdit.IsDirty ? "  (changed, not saved)" : ""));
      if (AnimationGraphEdit.Problems.Count > 0)
      {
        UIWidgets.SameLine();
        UIWidgets.TextColored(kProblem, $"{AnimationGraphEdit.Problems.Count} thing(s) wrong: it cannot be saved. Select nothing to read them.");
      }
    }

    private void Save()
    {
      Say(AnimationGraphEdit.Save());
    }

    private void Arrange()
    {
      arrange_asked = true;
      canvas.Arrange();
    }

    /// a state with a name no state has, to the right of the others or where it was asked for
    private void AddState(Vec2? at)
    {
      string name = "state";
      for (int n = 2; AnimationGraphEdit.FindState(name) != null; n++)
      {
        name = "state-" + n;
      }
      if (!at.HasValue)
      {
        Vec2? last = null;
        foreach (AnimationState state in AnimationGraphEdit.States)
        {
          if (canvas.NodePosition(NodeOf(state.Name)) is Vec2 there && (!last.HasValue || there.X > last.Value.X))
          {
            last = there;
          }
        }
        at = last.HasValue ? new Vec2(last.Value.X + kNodeStep, last.Value.Y) : null;
      }
      if (Say(AnimationGraphEdit.AddState(name, at)))
      {
        canvas.ClearSelection();
        canvas.SelectNode(NodeOf(name));
      }
    }

    /// the states by name: a graph with many is found by its list
    private void DrawStateList()
    {
      UIWidgets.SeparatorText("States");
      string? chosen = SelectedStateName();
      foreach (AnimationState state in AnimationGraphEdit.States)
      {
        if (UIWidgets.Selectable($"{state.Name}{(state.IsEntry ? "  (entry)" : "")}###animation-graph-state:{state.Name}", chosen == state.Name))
        {
          canvas.ClearSelection();
          canvas.SelectNode(NodeOf(state.Name));
        }
      }
      if (UIWidgets.Button("Add State###animation-graph-add-state"))
      {
        AddState(null);
      }

      UIWidgets.SeparatorText("Transitions");
      (string From, string To)? chosen_link = SelectedLink();
      var drawn = new HashSet<(string, string)>();
      foreach (AnimationTransition transition in AnimationGraphEdit.Transitions)
      {
        if (!drawn.Add((transition.From, transition.To)))
        {
          continue;
        }
        string from = transition.From.Length == 0 ? "any state" : transition.From;
        bool is_chosen = chosen_link.HasValue && chosen_link.Value.From == transition.From && chosen_link.Value.To == transition.To;
        if (UIWidgets.Selectable($"{from} > {transition.To}###animation-graph-link:{transition.From}:{transition.To}", is_chosen))
        {
          canvas.ClearSelection();
          canvas.SelectLink(LinkOf(transition.From, transition.To));
        }
      }
      if (AnimationGraphEdit.Transitions.Count == 0)
      {
        UIWidgets.TextDisabled("none");
      }
    }

    private void DrawParameters()
    {
      UIWidgets.SeparatorText("Parameters");
      foreach (AnimationParameter parameter in AnimationGraphEdit.Parameters)
      {
        UIWidgets.PushID("animation-graph-parameter:" + parameter.Index);
        if (Field("###parameter-name", parameter.Name, out string renamed, -30f, "", "parameter:" + parameter.Index))
        {
          Say(AnimationGraphEdit.RenameParameter(parameter, renamed));
        }
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton("x###parameter-remove"))
        {
          Say(AnimationGraphEdit.RemoveParameter(parameter));
          UIWidgets.PopID();
          return;
        }
        int kind = Choice("###parameter-kind", kKindNames[(int)parameter.Kind], kKindNames, 120f);
        if (kind >= 0 && kind != (int)parameter.Kind)
        {
          Say(AnimationGraphEdit.SetParameter(parameter, (AnimationParameterKind)kind, parameter.StartsAt));
        }
        UIWidgets.SameLine();
        switch (parameter.Kind)
        {
          case AnimationParameterKind.Flag:
          {
            bool up = parameter.StartsAt != 0f;
            if (UIWidgets.Checkbox("starts up###parameter-starts", ref up))
            {
              Say(AnimationGraphEdit.SetParameter(parameter, parameter.Kind, up ? 1f : 0f));
            }
            break;
          }

          case AnimationParameterKind.Trigger:
            UIWidgets.TextDisabled("starts down");
            break;

          default:
            if (Number("###parameter-starts", parameter.StartsAt, out float starts_at, 70f))
            {
              Say(AnimationGraphEdit.SetParameter(parameter, parameter.Kind, starts_at));
            }
            if (UIWidgets.IsItemHovered())
            {
              UIWidgets.SetTooltip("What it is when a play begins");
            }
            break;
        }
        DrawLiveValue(parameter);
        UIWidgets.PopID();
      }

      UIWidgets.Spacing();
      UIWidgets.SetNextItemWidth(-1f);
      UIWidgets.InputTextWithHint("###animation-graph-new-parameter", "a new parameter's name", ref new_parameter, 128);
      int new_kind = Choice("###animation-graph-new-parameter-kind", kKindNames[(int)new_parameter_kind], kKindNames, 120f);
      if (new_kind >= 0)
      {
        new_parameter_kind = (AnimationParameterKind)new_kind;
      }
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(new_parameter.Trim().Length == 0);
      if (UIWidgets.Button("Add###animation-graph-add-parameter") && Say(AnimationGraphEdit.AddParameter(new_parameter.Trim(), new_parameter_kind)))
      {
        new_parameter = "";
      }
      UIWidgets.EndDisabled();
    }

    /// what the object of the game has the parameter at, set here by hand as a script
    ///  would set it. it is the object's: the graph is not changed by it
    private void DrawLiveValue(AnimationParameter parameter)
    {
      if (live == null || !AnimationGraphEdit.TryGetLiveValue(parameter.Name, out float now))
      {
        return;
      }
      UIWidgets.TextColored(kLive, "now");
      UIWidgets.SameLine();
      switch (parameter.Kind)
      {
        case AnimationParameterKind.Flag:
        {
          bool up = now != 0f;
          if (UIWidgets.Checkbox("up###parameter-now", ref up))
          {
            AnimationGraphEdit.SetLiveValue(parameter.Name, up ? 1f : 0f);
          }
          break;
        }

        case AnimationParameterKind.Trigger:
          if (UIWidgets.SmallButton("Raise###parameter-now"))
          {
            AnimationGraphEdit.SetLiveValue(parameter.Name, 1f);
          }
          UIWidgets.SameLine();
          UIWidgets.TextDisabled(now != 0f ? "up" : "down");
          break;

        default:
          if (Number("###parameter-now", now, out float given, 70f))
          {
            AnimationGraphEdit.SetLiveValue(parameter.Name, given);
          }
          break;
      }
    }

    /// a state the object is in is lit, and through a transition the light goes from the
    ///  state that is left to the one that is entered
    private Vec4? HeaderOf(AnimationState state)
    {
      Vec4? plain = state.IsEntry ? kEntryHeader : null;
      if (live == null)
      {
        return plain;
      }
      float lit = 0f;
      if (state.Name == live.State)
      {
        lit = live.InTransition ? 1f - live.Faded : 1f;
      }
      else if (state.Name == live.Entering)
      {
        lit = live.Faded;
      }
      if (lit <= 0f)
      {
        return plain;
      }
      Vec4 from = plain ?? kPlainHeader;
      return new Vec4(from.X + (kLiveHeader.X - from.X) * lit, from.Y + (kLiveHeader.Y - from.Y) * lit, from.Z + (kLiveHeader.Z - from.Z) * lit, 1f);
    }

    private void DrawCanvas(Vec2 size)
    {
      /// the nodes are put where the editor's file for the graph has them, each time
      ///  that may have changed. a graph with no places is laid out by the canvas
      ulong revision = AnimationGraphEdit.Revision;
      if (!placed || revision != placed_revision)
      {
        placed = true;
        placed_revision = revision;
        if (AnimationGraphEdit.TryGetPlace(AnimationGraphEdit.AnyState, out Vec2 any_place))
        {
          canvas.SetNodePosition(NodeOf(AnimationGraphEdit.AnyState), any_place);
        }
        foreach (AnimationState state in AnimationGraphEdit.States)
        {
          if (AnimationGraphEdit.TryGetPlace(state.Name, out Vec2 place))
          {
            canvas.SetNodePosition(NodeOf(state.Name), place);
          }
        }
      }

      state_of_node.Clear();
      state_of_pin.Clear();
      canvas.Begin(size);
      /// every state can be left from here: it has no way in
      ulong any = NodeOf(AnimationGraphEdit.AnyState);
      canvas.BeginNode(any, "Any State", kAnyHeader);
      state_of_pin[canvas.OutputPin("out")] = "";
      canvas.EndNode();
      foreach (AnimationState state in AnimationGraphEdit.States)
      {
        ulong node = NodeOf(state.Name);
        state_of_node[node] = state.Name;
        canvas.BeginNode(node, state.IsEntry ? state.Name + "  (entry)" : state.Name, HeaderOf(state));
        state_of_pin[canvas.InputPin("in")] = state.Name;
        state_of_pin[canvas.OutputPin("out")] = state.Name;
        canvas.EndNode();
      }
      /// a link is every transition from one state to another: they are a list in the panel
      var drawn = new HashSet<(string, string)>();
      foreach (AnimationTransition transition in AnimationGraphEdit.Transitions)
      {
        if (drawn.Add((transition.From, transition.To)))
        {
          /// the link a transition under way goes along is lit
          bool taken = live != null && live.InTransition && transition.To == live.Entering && transition.From == live.State;
          canvas.Link(LinkOf(transition.From, transition.To), LinkLook.Arrow, taken ? kLive : null);
        }
      }
      canvas.End();

      foreach (CanvasLink asked in canvas.LinksAsked)
      {
        if (!state_of_pin.TryGetValue(asked.From, out string? from) || !state_of_pin.TryGetValue(asked.To, out string? to))
        {
          continue;
        }
        /// drawing a link makes the first transition: the rest are added in the panel
        if (drawn.Contains((from, to)) || Say(AnimationGraphEdit.AddTransition(from, to)))
        {
          canvas.ClearSelection();
          canvas.SelectLink(LinkOf(from, to));
        }
      }
      if (canvas.LinksUnwanted.Count > 0 || canvas.NodesUnwanted.Count > 0)
      {
        Remove(canvas.LinksUnwanted, canvas.NodesUnwanted);
      }
      if (canvas.ContextAsked is CanvasContext asked_context)
      {
        context = asked_context;
        UIWidgets.OpenPopup("animation-graph-context");
      }
      DrawContextMenu();

      /// where the nodes are is said back: a person's move, or their asking for the graph
      ///  to be laid out, is kept and can be undone; the canvas laying it out by itself
      ///  is only known
      if (canvas.NodesMoved.Count > 0)
      {
        KeepPlaces("Move State", true);
      }
      else if (canvas.Arranged)
      {
        KeepPlaces("Arrange", arrange_asked);
        arrange_asked = false;
      }
    }

    private void KeepPlaces(string step, bool recorded)
    {
      AnimationGraphEdit.BeginPlaces();
      if (canvas.NodePosition(NodeOf(AnimationGraphEdit.AnyState)) is Vec2 any_place)
      {
        AnimationGraphEdit.SetPlace(AnimationGraphEdit.AnyState, any_place);
      }
      foreach (AnimationState state in AnimationGraphEdit.States)
      {
        if (canvas.NodePosition(NodeOf(state.Name)) is Vec2 place)
        {
          AnimationGraphEdit.SetPlace(state.Name, place);
        }
      }
      AnimationGraphEdit.EndPlaces(step, recorded);
      /// they are where the canvas has them already
      placed_revision = AnimationGraphEdit.Revision;
    }

    /// links, and states with their transitions, out of the graph. several at once are one step
    private void Remove(IReadOnlyList<CanvasLink> links, IReadOnlyList<ulong> nodes)
    {
      var states = new List<string>();
      foreach (ulong node in nodes)
      {
        if (state_of_node.TryGetValue(node, out string? state))
        {
          states.Add(state);
        }
      }
      var pairs = new List<(string From, string To)>();
      foreach (CanvasLink link in links)
      {
        /// a transition of a state that is going goes with it
        if (state_of_pin.TryGetValue(link.From, out string? from) && state_of_pin.TryGetValue(link.To, out string? to) && !states.Contains(from) && !states.Contains(to))
        {
          pairs.Add((from, to));
        }
      }
      if (pairs.Count == 0 && states.Count == 0)
      {
        return;
      }

      AnimationGraphEdit.BeginStep(states.Count > 1 ? "Remove States" : states.Count == 1 ? "Remove State" : "Remove Transitions");
      foreach ((string from, string to) in pairs)
      {
        Say(AnimationGraphEdit.RemoveLink(from, to));
      }
      foreach (string state in states)
      {
        if (AnimationGraphEdit.FindState(state) is AnimationState found)
        {
          Say(AnimationGraphEdit.RemoveState(found));
        }
      }
      AnimationGraphEdit.EndStep();
      canvas.ClearSelection();
    }

    private void DrawContextMenu()
    {
      if (!UIWidgets.BeginPopup("animation-graph-context"))
      {
        return;
      }
      if (context is CanvasContext asked)
      {
        string? state_name = asked.Node is ulong node && state_of_node.TryGetValue(node, out string? named) ? named : null;
        if (state_name != null && AnimationGraphEdit.FindState(state_name) is AnimationState state)
        {
          if (UIWidgets.MenuItem("Make It the Entry State", "", false, !state.IsEntry))
          {
            Say(AnimationGraphEdit.SetEntry(state));
          }
          if (UIWidgets.MenuItem("Remove the State"))
          {
            Remove(Array.Empty<CanvasLink>(), new[] { NodeOf(state.Name) });
          }
        }
        else if (asked.Link is CanvasLink link)
        {
          if (UIWidgets.MenuItem("Remove Its Transitions"))
          {
            Remove(new[] { link }, Array.Empty<ulong>());
          }
        }
        else if (UIWidgets.MenuItem("Add a State Here"))
        {
          AddState(asked.Position);
        }
      }
      UIWidgets.EndPopup();
    }

    private string? SelectedStateName()
    {
      List<ulong> nodes = canvas.SelectedNodes();
      return nodes.Count == 1 && state_of_node.TryGetValue(nodes[0], out string? name) ? name : null;
    }

    private (string From, string To)? SelectedLink()
    {
      List<CanvasLink> links = canvas.SelectedLinks();
      if (links.Count == 1 && canvas.SelectedNodes().Count == 0 && state_of_pin.TryGetValue(links[0].From, out string? from) && state_of_pin.TryGetValue(links[0].To, out string? to))
      {
        return (from, to);
      }
      return null;
    }

    /// the copy on a model, turned by dragging on it: an object of the game while one is
    ///  followed, and otherwise the copy played on its own by the buttons under it
    private void DrawPreview()
    {
      UIWidgets.SeparatorText("Preview");
      UITexture picture = AnimationGraphPreview.Picture(out Vec2 uv_min, out Vec2 uv_max);
      if (!AnimationGraphPreview.Enabled)
      {
        UIWidgets.TextWrapped("The preview is turned off (`animation-graph-preview` in the editor's config).");
        return;
      }

      float side = MathF.Min(kPreviewSide, UIWidgets.GetContentRegionAvail().X);
      Vec2 at = UIWidgets.CursorPos;
      /// over the picture and not the picture itself, so that a drag turns the model and
      ///  does not move the window
      UIWidgets.InvisibleButton("###animation-graph-preview", side, side);
      bool held = UIWidgets.IsItemActive();
      Vec2 pointer = UIWidgets.MousePos;
      if (held && turning)
      {
        AnimationGraphPreview.Turn((turned_from.X - pointer.X) * kTurn, (pointer.Y - turned_from.Y) * kTurn);
      }
      turning = held;
      turned_from = pointer;
      UIWidgets.CursorPos = at;
      if (picture.IsValid)
      {
        Textures.Image(picture, new Vec2(side, side), uv_min, uv_max);
      }
      else
      {
        UIWidgets.Dummy(side, side);
      }

      /// an object of the game is the game's to play
      UIWidgets.BeginDisabled(AnimationGraphPreview.Followed);
      if (AnimationGraphPreview.Playing)
      {
        if (UIWidgets.Button("Pause###animation-graph-preview-pause"))
        {
          AnimationGraphPreview.Pause();
        }
      }
      else if (UIWidgets.Button("Play###animation-graph-preview-play"))
      {
        AnimationGraphPreview.Play();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Restart###animation-graph-preview-restart"))
      {
        AnimationGraphPreview.Restart();
      }
      UIWidgets.EndDisabled();

      string model = AnimationGraphPreview.Model;
      if (Widgets.PropertyAsset("Shown on", ref model, AssetKind.Model))
      {
        AnimationGraphPreview.Model = model;
      }
      string says = AnimationGraphPreview.Says;
      if (says.Length > 0)
      {
        UIWidgets.TextWrapped(says);
      }
      UIWidgets.Spacing();
    }

    private void DrawPanel()
    {
      DrawPreview();
      List<ulong> nodes = canvas.SelectedNodes();
      if (nodes.Count == 1 && nodes[0] == NodeOf(AnimationGraphEdit.AnyState))
      {
        UIWidgets.SeparatorText("Any State");
        UIWidgets.TextWrapped("A transition from here is tried in every state, after the state's own.");
        DrawAddTransition("");
        return;
      }
      if (SelectedStateName() is string state_name && AnimationGraphEdit.FindState(state_name) is AnimationState state)
      {
        DrawState(state);
        return;
      }
      if (SelectedLink() is (string From, string To) link)
      {
        DrawLink(link.From, link.To);
        return;
      }

      UIWidgets.TextWrapped("Select a state or a link to change it here.");
      if (AnimationGraphEdit.Problems.Count > 0)
      {
        UIWidgets.SeparatorText("What Is Wrong");
        foreach (string problem in AnimationGraphEdit.Problems)
        {
          UIWidgets.TextColored(kProblem, problem);
        }
      }
    }

    private void DrawState(AnimationState state)
    {
      UIWidgets.SeparatorText("State");
      if (Field("###animation-graph-state-name", state.Name, out string renamed))
      {
        if (Say(AnimationGraphEdit.RenameState(state, renamed)))
        {
          canvas.ClearSelection();
          canvas.SelectNode(NodeOf(renamed));
        }
        return;
      }
      if (state.IsEntry)
      {
        UIWidgets.TextDisabled("The entry state: where an object begins.");
      }
      else if (UIWidgets.Button("Make It the Entry State###animation-graph-make-entry"))
      {
        Say(AnimationGraphEdit.SetEntry(state));
        return;
      }

      UIWidgets.SeparatorText("Motion");
      bool blends = state.BlendBy.Length > 0;
      if (UIWidgets.RadioButton("A Clip###animation-graph-motion-clip", !blends) && blends)
      {
        Say(AnimationGraphEdit.SetBlendBy(state, ""));
        return;
      }
      UIWidgets.SameLine();
      if (UIWidgets.RadioButton("A Blend Along a Number###animation-graph-motion-blend", blends) && !blends)
      {
        string? number = null;
        foreach (AnimationParameter parameter in AnimationGraphEdit.Parameters)
        {
          if (parameter.Kind == AnimationParameterKind.Number || parameter.Kind == AnimationParameterKind.Whole)
          {
            number = parameter.Name;
            break;
          }
        }
        Say(number != null ? AnimationGraphEdit.SetBlendBy(state, number) : "Clips are mixed along a number: add a number parameter first.");
        return;
      }

      if (!blends)
      {
        if (DrawClip(state, -1, state.Clip))
        {
          return;
        }
      }
      else
      {
        var numbers = new List<string>();
        foreach (AnimationParameter parameter in AnimationGraphEdit.Parameters)
        {
          if (parameter.Kind == AnimationParameterKind.Number || parameter.Kind == AnimationParameterKind.Whole)
          {
            numbers.Add(parameter.Name);
          }
        }
        int along = Choice("along###animation-graph-blend-by", state.BlendBy, numbers, 160f);
        if (along >= 0 && numbers[along] != state.BlendBy)
        {
          Say(AnimationGraphEdit.SetBlendBy(state, numbers[along]));
          return;
        }
        for (int i = 0; i < state.Blend.Count; i++)
        {
          UIWidgets.PushID("animation-graph-blend:" + i);
          if (Number("at###blend-at", state.Blend[i].At, out float at, 70f))
          {
            Say(AnimationGraphEdit.SetBlendAt(state, i, at));
          }
          UIWidgets.SameLine();
          bool removed = UIWidgets.SmallButton("x###blend-remove");
          if (removed)
          {
            Say(AnimationGraphEdit.RemoveBlendClip(state, i));
          }
          bool changed = !removed && DrawClip(state, i, state.Blend[i]);
          UIWidgets.PopID();
          if (removed || changed)
          {
            return;
          }
        }
        if (UIWidgets.Button("Add a Clip###animation-graph-add-blend-clip"))
        {
          Say(AnimationGraphEdit.AddBlendClip(state));
          return;
        }
      }

      UIWidgets.SeparatorText("Playing");
      if (Number("speed###animation-graph-speed", state.Speed, out float speed, 90f))
      {
        Say(AnimationGraphEdit.SetState(state, speed, state.Looping));
        return;
      }
      bool looping = state.Looping;
      if (UIWidgets.Checkbox("loops###animation-graph-looping", ref looping))
      {
        Say(AnimationGraphEdit.SetState(state, state.Speed, looping));
        return;
      }

      DrawAddTransition(state.Name);
    }

    /// a clip of the object's own model by its name, or an .oanim dropped from the Assets
    ///  window. true when it was changed
    private bool DrawClip(AnimationState state, int blend_clip, AnimationClipName clip)
    {
      if (Field("###animation-graph-clip", clip.Name, out string named, -1f, "a clip of the model, by its name", "clip:" + blend_clip))
      {
        Say(AnimationGraphEdit.SetClip(state, blend_clip, named.Trim(), ""));
        return true;
      }
      UIWidgets.Button($"{(clip.Path.Length > 0 ? clip.Path : "or drop an .oanim here")}###animation-graph-clip-file", clip.Path.Length > 0 ? -30f : -1f);
      if (Widgets.AssetDropTarget(out _, kClips) is string dropped)
      {
        Say(AnimationGraphEdit.SetClip(state, blend_clip, "", FromTheFile(dropped)));
        return true;
      }
      if (clip.Path.Length > 0)
      {
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton("x###animation-graph-clip-clear"))
        {
          Say(AnimationGraphEdit.SetClip(state, blend_clip, "", ""));
          return true;
        }
      }
      return false;
    }

    /// a clip's file is written as a path from where the graph's file is
    private static string FromTheFile(string clip)
    {
      try
      {
        string folder = System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(AnimationGraphEdit.File)) ?? "";
        return System.IO.Path.GetRelativePath(folder, System.IO.Path.GetFullPath(clip)).Replace('\\', '/');
      }
      catch (Exception)
      {
        return clip.Replace('\\', '/');
      }
    }

    /// a transition from a state, or from any with no name, to a state that is picked
    private void DrawAddTransition(string from)
    {
      UIWidgets.SeparatorText("Transitions");
      var names = new List<string>();
      foreach (AnimationState state in AnimationGraphEdit.States)
      {
        names.Add(state.Name);
      }
      int to = Choice("###animation-graph-transition-to", "add a transition to...", names, -1f);
      if (to >= 0 && Say(AnimationGraphEdit.AddTransition(from, names[to])))
      {
        canvas.ClearSelection();
        canvas.SelectLink(LinkOf(from, names[to]));
      }
    }

    private void DrawLink(string from, string to)
    {
      UIWidgets.SeparatorText($"{(from.Length == 0 ? "any state" : from)} > {to}");
      UIWidgets.TextWrapped("Tried in this order: the first whose conditions hold is taken.");
      int total = AnimationGraphEdit.Transitions.Count;
      var parameter_names = new List<string>();
      foreach (AnimationParameter parameter in AnimationGraphEdit.Parameters)
      {
        parameter_names.Add(parameter.Name);
      }

      foreach (AnimationTransition transition in AnimationGraphEdit.Transitions)
      {
        if (transition.From != from || transition.To != to)
        {
          continue;
        }
        UIWidgets.PushID("animation-graph-transition:" + transition.Index);
        bool changed = DrawTransition(transition, total, parameter_names);
        UIWidgets.PopID();
        if (changed)
        {
          return;
        }
      }
      UIWidgets.Spacing();
      if (UIWidgets.Button("Add Another Transition###animation-graph-add-transition"))
      {
        Say(AnimationGraphEdit.AddTransition(from, to));
      }
    }

    /// true when the graph was changed: what is listed is then no longer what is there
    private bool DrawTransition(AnimationTransition transition, int total, List<string> parameter_names)
    {
      UIWidgets.Separator();
      UIWidgets.Text($"Number {transition.Index + 1} of the graph's {total}");
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(transition.Index == 0);
      bool earlier = UIWidgets.SmallButton("earlier###transition-earlier");
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(transition.Index + 1 >= total);
      bool later = UIWidgets.SmallButton("later###transition-later");
      UIWidgets.EndDisabled();
      if (earlier || later)
      {
        Say(AnimationGraphEdit.MoveTransition(transition, earlier ? -1 : 1));
        return true;
      }

      if (Number("exit time###transition-exit", transition.ExitTime, out float exit_time, 90f))
      {
        Say(AnimationGraphEdit.SetTransition(transition, exit_time, transition.Length));
        return true;
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip("The part of its length the state has to have played first, 0 to 1");
      }
      if (Number("seconds to fade###transition-length", transition.Length, out float length, 90f))
      {
        Say(AnimationGraphEdit.SetTransition(transition, transition.ExitTime, length));
        return true;
      }

      for (int i = 0; i < transition.Conditions.Count; i++)
      {
        AnimationCondition condition = transition.Conditions[i];
        UIWidgets.PushID("condition:" + i);
        bool changed = DrawCondition(transition, i, condition, parameter_names);
        UIWidgets.PopID();
        if (changed)
        {
          return true;
        }
      }
      if (transition.Conditions.Count == 0)
      {
        UIWidgets.TextDisabled("No conditions: it is taken as soon as it is tried.");
      }
      if (UIWidgets.SmallButton("Add a Condition###transition-add-condition"))
      {
        Say(AnimationGraphEdit.AddCondition(transition));
        return true;
      }
      UIWidgets.SameLine();
      if (UIWidgets.SmallButton("Remove the Transition###transition-remove"))
      {
        Say(AnimationGraphEdit.RemoveTransition(transition));
        return true;
      }
      return false;
    }

    private bool DrawCondition(AnimationTransition transition, int index, AnimationCondition condition, List<string> parameter_names)
    {
      int picked = Choice("###condition-parameter", condition.Parameter, parameter_names, 110f);
      if (picked >= 0 && parameter_names[picked] != condition.Parameter)
      {
        Say(AnimationGraphEdit.SetCondition(transition, index, parameter_names[picked], condition.How, condition.Value));
        return true;
      }
      UIWidgets.SameLine();
      if (condition.How == AnimationCompare.Triggered)
      {
        UIWidgets.TextDisabled("is raised");
      }
      else
      {
        int how = Choice("###condition-how", kCompareNames[(int)condition.How], kCompareNames, 110f);
        if (how >= 0 && how != (int)condition.How)
        {
          Say(AnimationGraphEdit.SetCondition(transition, index, condition.Parameter, (AnimationCompare)how, condition.Value));
          return true;
        }
        UIWidgets.SameLine();
        if (Number("###condition-value", condition.Value, out float value, 60f))
        {
          Say(AnimationGraphEdit.SetCondition(transition, index, condition.Parameter, condition.How, value));
          return true;
        }
      }
      UIWidgets.SameLine();
      if (UIWidgets.SmallButton("x###condition-remove"))
      {
        Say(AnimationGraphEdit.RemoveCondition(transition, index));
        return true;
      }
      return false;
    }

    /// a field of text that is the copy's until it is left: true then, with what was typed,
    ///  when that is not what the copy has
    private bool Field(string label, string current, out string given, float width = -1f, string hint = "", string? row = null)
    {
      /// rows of a list share a label: what is typed is kept by the row
      string key = row ?? label;
      if (!typed_over.TryGetValue(key, out string? over) || over != current)
      {
        typed_over[key] = current;
        typed[key] = current;
      }
      string text = typed[key];
      UIWidgets.SetNextItemWidth(width);
      UIWidgets.InputTextWithHint(label, hint, ref text, 256);
      typed[key] = text;
      given = text;
      if (!UIWidgets.IsItemDeactivatedAfterEdit() || text == current)
      {
        return false;
      }
      /// refused, it shows what the copy has again
      typed_over.Remove(key);
      return true;
    }

    /// a number that is the copy's until its field is left
    private bool Number(string label, float current, out float given, float width)
    {
      float value = current;
      UIWidgets.SetNextItemWidth(width);
      if (UIWidgets.InputFloat(label, ref value))
      {
        number_typed_in = label;
        number_typed = value;
      }
      given = current;
      if (!UIWidgets.IsItemDeactivatedAfterEdit() || number_typed_in != label)
      {
        return false;
      }
      number_typed_in = "";
      given = number_typed;
      return given != current;
    }

    /// a list to pick one of. the place of what was picked, or -1
    private static int Choice(string label, string shown, IReadOnlyList<string> options, float width)
    {
      int picked = -1;
      UIWidgets.SetNextItemWidth(width);
      if (UIWidgets.BeginCombo(label, shown))
      {
        for (int i = 0; i < options.Count; i++)
        {
          if (UIWidgets.Selectable(options[i], options[i] == shown))
          {
            picked = i;
          }
        }
        UIWidgets.EndCombo();
      }
      return picked;
    }

    /// shows why something was not done. true when it was
    private bool Say(string refusal)
    {
      if (refusal.Length == 0)
      {
        return true;
      }
      message = refusal;
      message_left = kMessageSeconds;
      return false;
    }
  }
}
