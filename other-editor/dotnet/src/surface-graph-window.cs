using System;
using System.Collections.Generic;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// one surface graph, changed on a copy that is the editor's own: its nodes and links
  ///  on the canvas, the selected node's values in the panel at the side, and under them
  ///  what is wrong with it and the .surface text it writes. the files are as they were
  ///  until Save, which writes the graph and the .surface file a material names
  [EditorWindow("surface-graph-editor", Title = "Surface Graph", DefaultWidth = 1180f, DefaultHeight = 640f)]
  public class SurfaceGraphWindow : UIWindow
  {
    private const float kPanelWidth = 360f;
    private const float kMessageSeconds = 6f;
    private const float kNumberWidth = 62f;
    /// ImGui's "this window or any window inside it"
    private const int kThisWindowAndItsChildren = 3;

    private static readonly Vec4 kEndHeader = new(0.16f, 0.42f, 0.24f, 1f);
    private static readonly Vec4 kValueHeader = new(0.16f, 0.30f, 0.50f, 1f);
    private static readonly Vec4 kPointHeader = new(0.14f, 0.38f, 0.40f, 1f);
    private static readonly Vec4 kReadyHeader = new(0.36f, 0.24f, 0.48f, 1f);
    private static readonly Vec4 kPlainHeader = new(0.20f, 0.20f, 0.23f, 1f);
    private static readonly Vec4 kProblemHeader = new(0.62f, 0.34f, 0.08f, 1f);
    private static readonly Vec4 kProblem = new(0.95f, 0.75f, 0.35f, 1f);

    private readonly NodeCanvas canvas = new("surface-graph");
    private readonly Dictionary<ulong, ulong> canvas_ids = new();
    private readonly Dictionary<ulong, ulong> node_of_canvas = new();
    private readonly Dictionary<ulong, (ulong Node, int Index)> input_of_pin = new();
    private readonly Dictionary<ulong, (ulong Node, int Index)> output_of_pin = new();
    private readonly HashSet<ulong> wrong_nodes = new();
    private readonly List<AssetEditor> editors = new();
    private readonly List<Command> commands = new();
    /// made once: a claim is made every frame
    private Action? save_claimed;

    private bool placed;
    private ulong placed_revision;
    private ulong seen_assets;
    private bool seen;

    /// what is typed in a field is the field's until it is left: by the field's label
    private readonly Dictionary<string, string> typed = new();
    private readonly Dictionary<string, string> typed_over = new();
    private string number_typed_in = "";
    private float number_typed;
    /// a colour that is dragged is one step of the undo, ended when the button is let go
    private bool colour_step;
    private bool colour_changed;

    /// the list of nodes to add one from: what is typed to search it, where on the canvas
    ///  the node goes, and the pin a link was drawn from to open it, if one was
    private string search = "";
    private Vec2 add_at;
    private ulong add_from_pin;

    private string message = "";
    private float message_left;
    private CanvasContext? context;

    protected override void OnInitialize()
    {
      editors.Add(AssetEditors.Register(AssetKind.SurfaceGraph, "Open in the Surface Graph Window", OpenAsset));
      save_claimed = Save;

      Add("surface-graph.save", "Save the Surface Graph", Save, () => SurfaceGraphEdit.IsOpen && SurfaceGraphEdit.IsDirty);
      Add("surface-graph.arrange", "Arrange the Surface Graph", () => canvas.Arrange(), () => SurfaceGraphEdit.IsOpen);
      Add("surface-graph.show-all", "Show the Whole Surface Graph", () => canvas.ShowEverything(), () => SurfaceGraphEdit.IsOpen);
      Add("surface-graph.remove-selected", "Remove the Selected Nodes and Links", () => Remove(canvas.SelectedLinks(), canvas.SelectedNodes()),
          () => SurfaceGraphEdit.IsOpen && (canvas.SelectedLinks().Count > 0 || canvas.SelectedNodes().Count > 0));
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
      bool same = SurfaceGraphEdit.IsOpen && SameFile(SurfaceGraphEdit.File, file);
      if (SurfaceGraphEdit.IsOpen && SurfaceGraphEdit.IsDirty && !same)
      {
        Open();
        return $"'{SurfaceGraphEdit.Name}' has changes that are not saved: save them, or revert them, in the Surface Graph window first.";
      }
      if (!same)
      {
        string refusal = SurfaceGraphEdit.Open(file);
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

    /// what the canvas knows a node of the graph by
    private ulong CanvasNode(ulong id)
    {
      if (!canvas_ids.TryGetValue(id, out ulong drawn))
      {
        drawn = Fnv.Hash("surface-graph-node:" + id);
        canvas_ids[id] = drawn;
      }
      return drawn;
    }

    protected override void OnRenderBody()
    {
      if (!SurfaceGraphEdit.IsOpen)
      {
        UIWidgets.TextWrapped("No surface graph is open. Double click one in the Assets window, or make one there: right click a folder, New Surface Graph.");
        return;
      }

      /// Ctrl+Z, Ctrl+Y and Ctrl+S are the copy's while this window is the one in front
      if (UIWidgets.IsWindowFocused(kThisWindowAndItsChildren))
      {
        EditFocus.Claim(SurfaceGraphEdit.History, save_claimed);
      }
      /// the file may have been written by something else: looked at when the asset
      ///  database says the disk changed, and not each frame
      ulong assets = Assets.Revision;
      if (!seen || assets != seen_assets)
      {
        seen = true;
        seen_assets = assets;
        SurfaceGraphEdit.CheckDisk();
      }
      if (colour_step && !colour_changed && !UIWidgets.IsMouseDown())
      {
        colour_step = false;
        SurfaceGraphEdit.EndStep();
      }
      colour_changed = false;

      DrawToolbar();
      if (SurfaceGraphEdit.ChangedOnDisk)
      {
        UIWidgets.TextColored(kProblem, "The file was written by something else, and this copy has changes of its own.");
        if (UIWidgets.Button("Read the File Again###surface-graph-reload"))
        {
          Say(SurfaceGraphEdit.Reload());
          placed = false;
        }
        UIWidgets.SameLine();
        if (UIWidgets.Button("Keep This Copy###surface-graph-keep"))
        {
          SurfaceGraphEdit.KeepCopy();
        }
      }
      UIWidgets.Separator();

      Vec2 available = UIWidgets.GetContentRegionAvail();
      float footer = UIWidgets.CalcTextSize("M").Y + 8f;
      float height = MathF.Max(120f, available.Y - footer);
      /// in a narrow window the panel gives way: the graph keeps a part
      float panel_width = MathF.Min(kPanelWidth, MathF.Max(180f, available.X * 0.32f));
      float canvas_width = MathF.Max(160f, available.X - panel_width - 8f);

      DrawCanvas(new Vec2(canvas_width, height));
      UIWidgets.SameLine();
      if (UIWidgets.BeginChild("surface-graph-panel", panel_width, height, ChildFlags.Borders))
      {
        DrawPanel();
      }
      UIWidgets.EndChild();

      if (message_left > 0f)
      {
        message_left -= Time.UnscaledDeltaTime;
        UIWidgets.TextColored(kProblem, message);
      }
      else
      {
        UIWidgets.TextDisabled(SurfaceGraphEdit.IsDirty ? "Changed here and not saved: the shader is as it was. Right click the canvas for the list of nodes."
                                                         : "As its file has it. Right click the canvas for the list of nodes; drag from an output to an input to join two.");
      }
    }

    private void DrawToolbar()
    {
      UIWidgets.BeginDisabled(!SurfaceGraphEdit.IsDirty);
      if (UIWidgets.Button("Save###surface-graph-save"))
      {
        Save();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Revert###surface-graph-revert"))
      {
        Say(SurfaceGraphEdit.Reload());
        placed = false;
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!SurfaceGraphEdit.History.CanUndo);
      if (UIWidgets.Button("Undo###surface-graph-undo"))
      {
        SurfaceGraphEdit.History.Undo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      UIWidgets.BeginDisabled(!SurfaceGraphEdit.History.CanRedo);
      if (UIWidgets.Button("Redo###surface-graph-redo"))
      {
        SurfaceGraphEdit.History.Redo();
      }
      UIWidgets.EndDisabled();
      UIWidgets.SameLine();
      if (UIWidgets.Button("Add Node###surface-graph-add-node"))
      {
        /// to the left of the first end, which is Surface
        IReadOnlyList<SurfaceNode> nodes = SurfaceGraphEdit.Nodes;
        OpenAddList(nodes.Count > 0 && canvas.NodePosition(CanvasNode(nodes[0].Id)) is Vec2 end ? new Vec2(end.X - 260f, end.Y) : new Vec2(0f, 0f), 0);
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Arrange###surface-graph-arrange"))
      {
        canvas.Arrange();
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Show All###surface-graph-show-all"))
      {
        canvas.ShowEverything();
      }
      UIWidgets.SameLine();
      UIWidgets.Text(System.IO.Path.GetFileName(SurfaceGraphEdit.File) + (SurfaceGraphEdit.IsDirty ? "  (changed, not saved)" : ""));
      if (SurfaceGraphEdit.Problems.Count > 0)
      {
        UIWidgets.SameLine();
        UIWidgets.TextColored(kProblem, $"{SurfaceGraphEdit.Problems.Count} thing(s) wrong: it cannot be saved.");
      }
    }

    private void Save()
    {
      Say(SurfaceGraphEdit.Save());
    }

    private static Vec4 HeaderOf(SurfaceNodeKind kind)
    {
      if (kind.Is(SurfaceNodeTraits.Fixed))
      {
        return kEndHeader;
      }
      return kind.Group switch
      {
        "Values" => kValueHeader,
        "Point" => kPointHeader,
        "Ready Made" => kReadyHeader,
        _ => kPlainHeader,
      };
    }

    private static string TitleOf(SurfaceNode node)
    {
      if (node.Name.Length > 0)
      {
        return $"{node.Kind.Title}  '{node.Name}'";
      }
      return node.Kind.Word == "number" ? $"Number  {node.Value.X:0.###}" : node.Kind.Title;
    }

    private static string Numbers(int width)
    {
      return width <= 1 ? "a number" : $"{width} numbers";
    }

    private void DrawCanvas(Vec2 size)
    {
      IReadOnlyList<SurfaceNode> nodes = SurfaceGraphEdit.Nodes;
      /// the nodes are put where the copy has them, each time that may have changed
      ulong revision = SurfaceGraphEdit.Revision;
      if (!placed || revision != placed_revision)
      {
        placed = true;
        placed_revision = revision;
        foreach (SurfaceNode node in nodes)
        {
          canvas.SetNodePosition(CanvasNode(node.Id), node.At);
        }
      }

      node_of_canvas.Clear();
      input_of_pin.Clear();
      output_of_pin.Clear();
      wrong_nodes.Clear();
      foreach (SurfaceGraphProblem problem in SurfaceGraphEdit.Problems)
      {
        wrong_nodes.Add(problem.Node);
      }

      canvas.Begin(size);
      foreach (SurfaceNode node in nodes)
      {
        ulong drawn = CanvasNode(node.Id);
        node_of_canvas[drawn] = node.Id;
        canvas.BeginNode(drawn, TitleOf(node), wrong_nodes.Contains(node.Id) ? kProblemHeader : HeaderOf(node.Kind));
        foreach (SurfaceNodeInput input in node.Inputs)
        {
          input_of_pin[canvas.InputPin(input.Name)] = (node.Id, input.Index);
        }
        foreach (SurfaceNodeOutput output in node.Outputs)
        {
          output_of_pin[canvas.OutputPin(output.Name)] = (node.Id, output.Index);
        }
        canvas.EndNode();
      }
      foreach (SurfaceNode node in nodes)
      {
        foreach (SurfaceNodeInput input in node.Inputs)
        {
          if (input.IsJoined && SurfaceGraphEdit.Find(input.From) is SurfaceNode from && input.Output < from.Outputs.Count)
          {
            canvas.Link(NodeCanvas.PinId(CanvasNode(from.Id), from.Outputs[input.Output].Name, PinDirection.Output), NodeCanvas.PinId(CanvasNode(node.Id), input.Name, PinDirection.Input));
          }
        }
      }
      canvas.End();

      /// a link moved from one input to another is taken off the first and then asked for
      if (canvas.LinksUnwanted.Count > 0 || canvas.NodesUnwanted.Count > 0)
      {
        Remove(canvas.LinksUnwanted, canvas.NodesUnwanted);
      }
      foreach (CanvasLink asked in canvas.LinksAsked)
      {
        if (output_of_pin.TryGetValue(asked.From, out (ulong Node, int Index) from) && input_of_pin.TryGetValue(asked.To, out (ulong Node, int Index) to))
        {
          Say(SurfaceGraphEdit.Link(from.Node, from.Index, to.Node, to.Index));
        }
      }
      /// a link let go of over nothing asks what it is to be joined to
      if (canvas.PinDropped(out ulong dropped_pin, out Vec2 dropped_at))
      {
        OpenAddList(dropped_at, dropped_pin);
      }
      if (canvas.ContextAsked is CanvasContext asked_context)
      {
        if (asked_context.Node.HasValue || asked_context.Link.HasValue)
        {
          context = asked_context;
          UIWidgets.OpenPopup("surface-graph-context");
        }
        else
        {
          OpenAddList(asked_context.Position, 0);
        }
      }
      DrawContextMenu();
      DrawAddList();

      /// where the nodes are is part of the graph: a move, or the graph laid out, is a change
      if (canvas.NodesMoved.Count > 0)
      {
        KeepPlaces("Move Nodes");
      }
      else if (canvas.Arranged)
      {
        KeepPlaces("Arrange");
      }
    }

    private void KeepPlaces(string step)
    {
      SurfaceGraphEdit.BeginStep(step);
      foreach (SurfaceNode node in SurfaceGraphEdit.Nodes)
      {
        if (canvas.NodePosition(CanvasNode(node.Id)) is Vec2 place && (place.X != node.At.X || place.Y != node.At.Y))
        {
          SurfaceGraphEdit.Move(node.Id, place);
        }
      }
      SurfaceGraphEdit.EndStep();
      /// they are where the canvas has them already
      placed_revision = SurfaceGraphEdit.Revision;
    }

    /// links and nodes out of the graph. several at once are one step
    private void Remove(IReadOnlyList<CanvasLink> links, IReadOnlyList<ulong> nodes)
    {
      var inputs = new List<(ulong Node, int Index)>();
      foreach (CanvasLink link in links)
      {
        if (input_of_pin.TryGetValue(link.To, out (ulong Node, int Index) input))
        {
          inputs.Add(input);
        }
      }
      var ids = new List<ulong>();
      foreach (ulong drawn in nodes)
      {
        if (node_of_canvas.TryGetValue(drawn, out ulong id))
        {
          ids.Add(id);
        }
      }
      if (inputs.Count == 0 && ids.Count == 0)
      {
        return;
      }

      SurfaceGraphEdit.BeginStep(ids.Count > 1 ? "Remove Nodes" : ids.Count == 1 ? "Remove a Node" : "Remove Links");
      foreach ((ulong node, int index) in inputs)
      {
        Say(SurfaceGraphEdit.Unlink(node, index));
      }
      foreach (ulong id in ids)
      {
        Say(SurfaceGraphEdit.RemoveNode(id));
      }
      SurfaceGraphEdit.EndStep();
      canvas.ClearSelection();
    }

    private void DrawContextMenu()
    {
      if (!UIWidgets.BeginPopup("surface-graph-context"))
      {
        return;
      }
      if (context is CanvasContext asked)
      {
        if (asked.Node is ulong drawn && node_of_canvas.TryGetValue(drawn, out ulong id) && SurfaceGraphEdit.Find(id) is SurfaceNode node)
        {
          UIWidgets.TextDisabled(node.Kind.Title);
          if (UIWidgets.MenuItem("Remove the Node", "", false, !node.Kind.Is(SurfaceNodeTraits.Fixed)))
          {
            Remove(Array.Empty<CanvasLink>(), new[] { drawn });
          }
          if (UIWidgets.MenuItem("Take Off What Is Joined to It"))
          {
            SurfaceGraphEdit.BeginStep("Remove Links");
            foreach (SurfaceNodeInput input in node.Inputs)
            {
              if (input.IsJoined)
              {
                Say(SurfaceGraphEdit.Unlink(node.Id, input.Index));
              }
            }
            SurfaceGraphEdit.EndStep();
          }
        }
        else if (asked.Link is CanvasLink link)
        {
          if (UIWidgets.MenuItem("Remove the Link"))
          {
            Remove(new[] { link }, Array.Empty<ulong>());
          }
        }
      }
      UIWidgets.EndPopup();
    }

    private void OpenAddList(Vec2 at, ulong from_pin)
    {
      add_at = at;
      add_from_pin = from_pin;
      search = "";
      UIWidgets.OpenPopup("surface-graph-add");
    }

    /// the kinds of node by group, or with something typed those whose name has it
    private void DrawAddList()
    {
      if (!UIWidgets.BeginPopup("surface-graph-add"))
      {
        return;
      }
      if (UIWidgets.IsWindowAppearing())
      {
        UIWidgets.SetKeyboardFocusHere();
      }
      UIWidgets.SetNextItemWidth(200f);
      UIWidgets.InputTextWithHint("###surface-graph-search", "search the nodes", ref search, 64);

      SurfaceNodeKind? picked = null;
      string wanted = search.Trim();
      if (wanted.Length > 0)
      {
        foreach (SurfaceNodeKind kind in SurfaceGraphEdit.Kinds)
        {
          if (!kind.Is(SurfaceNodeTraits.Fixed) && kind.Title.Contains(wanted, StringComparison.OrdinalIgnoreCase) && UIWidgets.Selectable($"{kind.Title}###surface-graph-add:{kind.Word}"))
          {
            picked = kind;
          }
        }
      }
      else
      {
        string group = "";
        bool open = false;
        foreach (SurfaceNodeKind kind in SurfaceGraphEdit.Kinds)
        {
          if (kind.Is(SurfaceNodeTraits.Fixed))
          {
            continue;
          }
          if (kind.Group != group)
          {
            if (open)
            {
              UIWidgets.EndMenu();
            }
            group = kind.Group;
            open = UIWidgets.BeginMenu(group);
          }
          if (open && UIWidgets.MenuItem(kind.Title))
          {
            picked = kind;
          }
        }
        if (open)
        {
          UIWidgets.EndMenu();
        }
      }
      if (picked != null)
      {
        AddPicked(picked);
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndPopup();
    }

    /// the node, and with a link drawn to open the list, that link to the first of the
    ///  node's pins that takes it
    private void AddPicked(SurfaceNodeKind kind)
    {
      SurfaceGraphEdit.BeginStep("Add a Node");
      if (Say(SurfaceGraphEdit.AddNode(kind.Word, add_at, out ulong made)) && SurfaceGraphEdit.Find(made) is SurfaceNode node)
      {
        if (output_of_pin.TryGetValue(add_from_pin, out (ulong Node, int Index) from))
        {
          foreach (SurfaceNodeInput input in node.Inputs)
          {
            if (SurfaceGraphEdit.Link(from.Node, from.Index, made, input.Index).Length == 0)
            {
              break;
            }
          }
        }
        else if (input_of_pin.TryGetValue(add_from_pin, out (ulong Node, int Index) to))
        {
          foreach (SurfaceNodeOutput output in node.Outputs)
          {
            if (SurfaceGraphEdit.Link(made, output.Index, to.Node, to.Index).Length == 0)
            {
              break;
            }
          }
        }
        canvas.ClearSelection();
        canvas.SelectNode(CanvasNode(made));
      }
      SurfaceGraphEdit.EndStep();
      add_from_pin = 0;
    }

    private void DrawPanel()
    {
      List<ulong> selected = canvas.SelectedNodes();
      if (selected.Count == 1 && node_of_canvas.TryGetValue(selected[0], out ulong id) && SurfaceGraphEdit.Find(id) is SurfaceNode node)
      {
        DrawNode(node);
      }
      else
      {
        UIWidgets.TextDisabled(selected.Count > 1 ? $"{selected.Count} nodes are selected." : "Select a node to change what it is.");
      }

      IReadOnlyList<SurfaceGraphProblem> problems = SurfaceGraphEdit.Problems;
      if (problems.Count > 0)
      {
        UIWidgets.SeparatorText("What Is Wrong");
        for (int i = 0; i < problems.Count; i++)
        {
          UIWidgets.PushID(i);
          if (UIWidgets.Selectable($"{problems[i].Text}###surface-graph-problem") && problems[i].Node != 0)
          {
            canvas.ClearSelection();
            canvas.SelectNode(CanvasNode(problems[i].Node));
          }
          UIWidgets.PopID();
        }
      }

      UIWidgets.SeparatorText("The Text It Writes");
      UIWidgets.TextDisabled(System.IO.Path.GetFileName(SurfaceGraphEdit.SurfaceFile));
      string text = SurfaceGraphEdit.Text;
      UIWidgets.InputTextMultiline("###surface-graph-text", ref text, text.Length * 2 + 64, -1f, MathF.Max(140f, UIWidgets.GetContentRegionAvail().Y), InputTextFlags.ReadOnly);
    }

    private void DrawNode(SurfaceNode node)
    {
      SurfaceNodeKind kind = node.Kind;
      UIWidgets.SeparatorText(kind.Title);
      if (kind.Is(SurfaceNodeTraits.Fixed))
      {
        UIWidgets.TextWrapped(kind.Word == "surface" ? "What the surface is at a point. An input with nothing joined to it is left as the material makes it."
                                                       : "A vertex, before the object's pose and its place, in the model's own space. An input with nothing joined to it is left as the model has it.");
      }
      if (kind.Is(SurfaceNodeTraits.Named))
      {
        UIWidgets.Text("Name");
        UIWidgets.SameLine();
        if (Field("###surface-graph-name", node.Name, out string name, -1f, kind.Is(SurfaceNodeTraits.Picture) ? "a material gives its texture by it" : "none: written into the text", $"name:{node.Id}"))
        {
          Say(SurfaceGraphEdit.SetName(node.Id, name.Trim()));
        }
        if (node.Name.Length > 0)
        {
          UIWidgets.TextDisabled("A row of every material that names the shader.");
        }
      }
      if (kind.Is(SurfaceNodeTraits.Sized))
      {
        var sizes = new List<string>();
        for (int size = kind.LeastSize; size <= kind.MostSize; size++)
        {
          sizes.Add(Numbers(size));
        }
        UIWidgets.Text("It is");
        UIWidgets.SameLine();
        int picked = Choice("###surface-graph-size", Numbers(node.Size), sizes, 140f);
        if (picked >= 0 && kind.LeastSize + picked != node.Size)
        {
          Say(SurfaceGraphEdit.SetSize(node.Id, kind.LeastSize + picked));
        }
      }
      if (kind.Is(SurfaceNodeTraits.Valued))
      {
        int width = kind.Is(SurfaceNodeTraits.Sized) ? node.Size : kind.Width;
        if (kind.Word == "color")
        {
          DrawColour(node, width);
        }
        else if (Values($"surface-graph-value:{node.Id}", node.Value, width, out Vec4 given))
        {
          Say(SurfaceGraphEdit.SetValue(node.Id, given));
        }
      }
      if (kind.Is(SurfaceNodeTraits.Code))
      {
        UIWidgets.TextWrapped("One expression of GLSL. a, b, c and d are what is joined to its inputs.");
        if (Field("###surface-graph-code", node.Code, out string code, -1f, "a * b", $"code:{node.Id}"))
        {
          Say(SurfaceGraphEdit.SetCode(node.Id, code));
        }
      }

      if (node.Inputs.Count > 0)
      {
        UIWidgets.SeparatorText("Inputs");
      }
      foreach (SurfaceNodeInput input in node.Inputs)
      {
        UIWidgets.PushID(input.Index);
        if (input.IsJoined)
        {
          SurfaceNode? from = SurfaceGraphEdit.Find(input.From);
          string output = from != null && from.Outputs.Count > 1 && input.Output < from.Outputs.Count ? "'s " + from.Outputs[input.Output].Name : "";
          UIWidgets.Text($"{input.Name}: {(from != null ? TitleOf(from) : "a node that is gone")}{output}");
          UIWidgets.SameLine();
          if (UIWidgets.SmallButton("x###surface-graph-unlink"))
          {
            Say(SurfaceGraphEdit.Unlink(node.Id, input.Index));
          }
        }
        else if (input.IsTyped)
        {
          UIWidgets.Text(input.Name);
          UIWidgets.SameLine();
          if (Values($"surface-graph-input:{node.Id}:{input.Index}", input.Value, input.Width, out Vec4 given))
          {
            Say(SurfaceGraphEdit.SetInputValue(node.Id, input.Index, given));
          }
        }
        else
        {
          UIWidgets.TextDisabled(kind.Is(SurfaceNodeTraits.Fixed) ? $"{input.Name}: as it is" : $"{input.Name}: the point's own");
        }
        UIWidgets.PopID();
      }
      if (node.Outputs.Count > 0)
      {
        UIWidgets.SeparatorText("Outputs");
      }
      foreach (SurfaceNodeOutput output in node.Outputs)
      {
        UIWidgets.TextDisabled($"{output.Name}: {Numbers(output.Width)}");
      }
    }

    /// a colour that is dragged is set as it goes, all of it one step of the undo
    private void DrawColour(SurfaceNode node, int width)
    {
      Vec4 value = node.Value;
      bool changed;
      if (width == 4)
      {
        changed = UIWidgets.ColorEdit4("###surface-graph-colour", ref value);
      }
      else
      {
        var rgb = new Vec3(value.X, value.Y, value.Z);
        changed = UIWidgets.ColorEdit3("###surface-graph-colour", ref rgb);
        value = new Vec4(rgb.X, rgb.Y, rgb.Z, value.W);
      }
      if (!changed)
      {
        return;
      }
      if (!colour_step)
      {
        colour_step = true;
        SurfaceGraphEdit.BeginStep("Change a Colour");
      }
      colour_changed = true;
      Say(SurfaceGraphEdit.SetValue(node.Id, value));
    }

    /// as many number fields in a row as a value has numbers. true when one was left
    ///  with something else in it, with the value as it then is
    private bool Values(string key, Vec4 current, int width, out Vec4 given)
    {
      given = current;
      bool changed = false;
      for (int i = 0; i < width && i < 4; i++)
      {
        if (i > 0)
        {
          UIWidgets.SameLine();
        }
        float now = i == 0 ? current.X : i == 1 ? current.Y : i == 2 ? current.Z : current.W;
        if (!Number($"###{key}:{i}", now, out float typed_number, kNumberWidth))
        {
          continue;
        }
        changed = true;
        switch (i)
        {
          case 0: given.X = typed_number; break;
          case 1: given.Y = typed_number; break;
          case 2: given.Z = typed_number; break;
          default: given.W = typed_number; break;
        }
      }
      return changed;
    }

    /// a field of text that is the copy's until it is left: true then, with what was typed,
    ///  when that is not what the copy has
    private bool Field(string label, string current, out string given, float width, string hint, string key)
    {
      if (!typed_over.TryGetValue(key, out string? over) || over != current)
      {
        typed_over[key] = current;
        typed[key] = current;
      }
      string text = typed[key];
      UIWidgets.SetNextItemWidth(width);
      UIWidgets.InputTextWithHint(label, hint, ref text, 512);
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
