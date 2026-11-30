using System;
using System.Collections.Generic;
using Other.Core;
using OtherCsBindings;

namespace Other.UI
{
  public enum PinDirection
  {
    Input = 0,
    Output = 1,
  }

  /// how a link is drawn
  [Flags]
  public enum LinkLook
  {
    Plain = 0,
    Dashed = 1,
    /// an arrow at the end it arrives at
    Arrow = 2,
    /// it carries what its node made the frame before to a node that runs earlier: drawn
    ///  apart from the rest, round under the nodes, and left out of how the canvas arranges
    ///  the graph
    FromLastFrame = 4,
  }

  public enum CanvasOption
  {
    /// an input takes one link. on unless it is turned off
    OneLinkPerInput = 0,
    /// a node's output may be joined to its own input. off unless it is turned on
    AllowSelfLinks = 1,
    /// a press on an input that has a link picks that link up by its end. on unless it is turned off
    DetachLinksFromInputs = 2,
    SnapToGrid = 3,
    /// a graph none of whose nodes has a place is laid out by the canvas. on unless it is turned off
    ArrangeUnplaced = 4,
  }

  /// a link, by the two pins it joins: from an output to an input
  public readonly struct CanvasLink : IEquatable<CanvasLink>
  {
    public readonly ulong From;
    public readonly ulong To;

    public CanvasLink(ulong from, ulong to)
    {
      From = from;
      To = to;
    }

    public bool Equals(CanvasLink other) { return From == other.From && To == other.To; }
    public override bool Equals(object? obj) { return obj is CanvasLink other && Equals(other); }
    public override int GetHashCode() { return HashCode.Combine(From, To); }
  }

  /// a node that was dragged, once the drag has ended. places are in the canvas's own space
  public readonly struct NodeMove
  {
    public readonly ulong Node;
    public readonly Vec2 From;
    public readonly Vec2 To;

    public NodeMove(ulong node, Vec2 from, Vec2 to)
    {
      Node = node;
      From = from;
      To = to;
    }
  }

  /// a right click on the canvas that was not a drag: on a node, on a link, or on neither
  public readonly struct CanvasContext
  {
    public readonly ulong? Node;
    public readonly CanvasLink? Link;
    /// in the canvas's own space
    public readonly Vec2 Position;

    public CanvasContext(ulong? node, CanvasLink? link, Vec2 position)
    {
      Node = node;
      Link = link;
      Position = position;
    }
  }

  /// a canvas of nodes, pins and links. it is drawn each frame from what it is told there
  ///  is, between Begin and End, and it changes nothing itself: what a person did comes back
  ///  after End as things to answer (a link asked for, a link or a node not wanted, a node
  ///  moved), and the next frame shows what the caller made of them.
  ///  a canvas is known by its name: its view and its nodes' places are kept by the engine,
  ///  and are still there after the scripts are built again
  public sealed class NodeCanvas
  {
    [NativeFunction("UICanvasPinId")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, int, ulong> NativePinId;
    [NativeFunction("UICanvasBegin")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, float, float, void> NativeBegin;
    [NativeFunction("UICanvasEnd")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeEnd;
    [NativeFunction("UICanvasBeginNode")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, byte*, uint, void> NativeBeginNode;
    [NativeFunction("UICanvasEndNode")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeEndNode;
    [NativeFunction("UICanvasBeginPin")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, int, uint, ulong> NativeBeginPin;
    [NativeFunction("UICanvasEndPin")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeEndPin;
    [NativeFunction("UICanvasLink")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, ulong, uint, int, void> NativeLink;
    [NativeFunction("UICanvasOrderHint")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, ulong, void> NativeOrderHint;

    [NativeFunction("UICanvasEventCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, int> NativeEventCount;
    [NativeFunction("UICanvasEventLink")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, int, ulong*, ulong*, void> NativeEventLink;
    [NativeFunction("UICanvasUnwantedNode")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, ulong> NativeUnwantedNode;
    [NativeFunction("UICanvasMovedNode")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, float*, ulong> NativeMovedNode;
    [NativeFunction("UICanvasPinDropped")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong*, float*, float*, NativeBool32> NativePinDropped;
    [NativeFunction("UICanvasNodeOpened")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong*, NativeBool32> NativeNodeOpened;
    [NativeFunction("UICanvasContext")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int*, ulong*, ulong*, ulong*, float*, float*, NativeBool32> NativeContext;
    [NativeFunction("UICanvasArranged")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeArranged;

    [NativeFunction("UICanvasSelectedNodeCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int> NativeSelectedNodeCount;
    [NativeFunction("UICanvasSelectedNode")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, ulong> NativeSelectedNode;
    [NativeFunction("UICanvasSelectedLinkCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int> NativeSelectedLinkCount;
    [NativeFunction("UICanvasSelectedLink")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, ulong*, ulong*, void> NativeSelectedLink;
    [NativeFunction("UICanvasSelectNode")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, NativeBool32, void> NativeSelectNode;
    [NativeFunction("UICanvasSelectLink")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, ulong, NativeBool32, void> NativeSelectLink;
    [NativeFunction("UICanvasClearSelection")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeClearSelection;

    [NativeFunction("UICanvasNodePosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, float*, float*, NativeBool32> NativeNodePosition;
    [NativeFunction("UICanvasNodeSize")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, float*, float*, NativeBool32> NativeNodeSize;
    [NativeFunction("UICanvasSetNodePosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, float, float, void> NativeSetNodePosition;
    [NativeFunction("UICanvasNodeRect")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, float*, NativeBool32> NativeNodeRect;
    [NativeFunction("UICanvasPinPosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, ulong, float*, float*, NativeBool32> NativePinPosition;

    [NativeFunction("UICanvasGetView")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, float*, float*, float*, void> NativeGetView;
    [NativeFunction("UICanvasSetView")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, float, float, float, void> NativeSetView;
    [NativeFunction("UICanvasShowEverything")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeShowEverything;
    [NativeFunction("UICanvasArrange")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, void> NativeArrange;
    [NativeFunction("UICanvasSetOption")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, NativeBool32, void> NativeSetOption;

    private const int kLinksAsked = 0;
    private const int kLinksUnwanted = 1;
    private const int kNodesUnwanted = 2;
    private const int kNodesMoved = 3;

    private readonly string name;
    private readonly ulong id;

    private readonly List<CanvasLink> links_asked = new();
    private readonly List<CanvasLink> links_unwanted = new();
    private readonly List<ulong> nodes_unwanted = new();
    private readonly List<NodeMove> nodes_moved = new();

    /// the name is what the engine keeps the canvas's view and places by: one name, one canvas
    public NodeCanvas(string name)
    {
      this.name = name;
      id = Fnv.Hash("node-canvas:" + name);
    }

    public string Name => name;

    /// the id a pin of that name has on a node, without drawing it: for telling which pin
    ///  an answer is about
    public static ulong PinId(ulong node, string pin_name, PinDirection direction)
    {
      unsafe
      {
        using var text = new Utf8Arg(pin_name, stackalloc byte[Utf8Arg.StackSize]);
        return NativePinId(node, text.Pointer, (int)direction);
      }
    }

    /// opens the canvas in the window being drawn. a size of nothing takes the room there is
    public void Begin(Vec2 size = default)
    {
      links_asked.Clear();
      links_unwanted.Clear();
      nodes_unwanted.Clear();
      nodes_moved.Clear();
      unsafe
      {
        using var text = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        NativeBegin(id, text.Pointer, size.X, size.Y);
      }
    }

    /// closes it, and reads what happened in the frame
    public void End()
    {
      unsafe
      {
        NativeEnd(id);
        ReadLinks(kLinksAsked, links_asked);
        ReadLinks(kLinksUnwanted, links_unwanted);
        int unwanted = NativeEventCount(id, kNodesUnwanted);
        for (int i = 0; i < unwanted; i++)
        {
          nodes_unwanted.Add(NativeUnwantedNode(id, i));
        }
        int moved = NativeEventCount(id, kNodesMoved);
        float* places = stackalloc float[4];
        for (int i = 0; i < moved; i++)
        {
          ulong node = NativeMovedNode(id, i, places);
          nodes_moved.Add(new NodeMove(node, new Vec2(places[0], places[1]), new Vec2(places[2], places[3])));
        }
      }
    }

    private unsafe void ReadLinks(int list, List<CanvasLink> into)
    {
      int count = NativeEventCount(id, list);
      for (int i = 0; i < count; i++)
      {
        ulong from = 0;
        ulong to = 0;
        NativeEventLink(id, list, i, &from, &to);
        into.Add(new CanvasLink(from, to));
      }
    }

    /// a node, known by an id of the caller's: its title can change and it keeps its place.
    ///  between this and EndNode go its pins, and any widgets it holds
    public void BeginNode(ulong node, string title, Vec4? header_color = null)
    {
      unsafe
      {
        using var text = new Utf8Arg(title, stackalloc byte[Utf8Arg.StackSize]);
        NativeBeginNode(id, node, text.Pointer, header_color.HasValue ? DrawList.Pack(header_color.Value) : 0u);
      }
    }

    public void EndNode() { unsafe { NativeEndNode(id); } }

    /// a pin with its name as its label. a pin's name is its own on its node
    public ulong InputPin(string pin_name, Vec4? color = null)
    {
      ulong pin = BeginPin(pin_name, PinDirection.Input, color);
      EndPin();
      return pin;
    }

    public ulong OutputPin(string pin_name, Vec4? color = null)
    {
      ulong pin = BeginPin(pin_name, PinDirection.Output, color);
      EndPin();
      return pin;
    }

    /// a pin whose row holds more than its label: what is drawn before EndPin is on that row
    public ulong BeginPin(string pin_name, PinDirection direction, Vec4? color = null)
    {
      unsafe
      {
        using var text = new Utf8Arg(pin_name, stackalloc byte[Utf8Arg.StackSize]);
        return NativeBeginPin(id, text.Pointer, (int)direction, color.HasValue ? DrawList.Pack(color.Value) : 0u);
      }
    }

    public void EndPin() { unsafe { NativeEndPin(id); } }

    /// a link from an output pin to an input pin, both of nodes drawn this frame. said
    ///  outside every node
    public void Link(ulong from_pin, ulong to_pin, LinkLook look = LinkLook.Plain, Vec4? color = null)
    {
      unsafe { NativeLink(id, from_pin, to_pin, color.HasValue ? DrawList.Pack(color.Value) : 0u, (int)look); }
    }

    public void Link(CanvasLink link, LinkLook look = LinkLook.Plain, Vec4? color = null) { Link(link.From, link.To, look, color); }

    /// one node comes before another though no link joins them. nothing is drawn; the
    ///  canvas keeps to it when it arranges the graph
    public void OrderHint(ulong earlier_node, ulong later_node)
    {
      unsafe { NativeOrderHint(id, earlier_node, later_node); }
    }

    /// links drawn by hand from an output pin to an input pin that will take one. the canvas
    ///  made nothing: the link is there next frame if it is said to be
    public IReadOnlyList<CanvasLink> LinksAsked => links_asked;
    /// links to take off: dragged off a pin, or selected when Delete was pressed
    public IReadOnlyList<CanvasLink> LinksUnwanted => links_unwanted;
    /// the nodes selected when Delete was pressed
    public IReadOnlyList<ulong> NodesUnwanted => nodes_unwanted;
    public IReadOnlyList<NodeMove> NodesMoved => nodes_moved;

    /// a link drawn from a pin and let go of over nothing: the pin, and where in the
    ///  canvas's own space
    public bool PinDropped(out ulong pin, out Vec2 position)
    {
      unsafe
      {
        ulong from = 0;
        float x = 0f;
        float y = 0f;
        bool dropped = NativePinDropped(id, &from, &x, &y);
        pin = from;
        position = new Vec2(x, y);
        return dropped;
      }
    }

    /// the node that was double-clicked this frame, if one was
    public ulong? NodeOpened
    {
      get
      {
        unsafe
        {
          ulong node = 0;
          return NativeNodeOpened(id, &node) ? node : null;
        }
      }
    }

    /// a right click that was not a drag, and what it was on
    public CanvasContext? ContextAsked
    {
      get
      {
        unsafe
        {
          int on = 0;
          ulong node = 0;
          ulong from = 0;
          ulong to = 0;
          float x = 0f;
          float y = 0f;
          if (!NativeContext(id, &on, &node, &from, &to, &x, &y))
          {
            return null;
          }
          return new CanvasContext(on == 1 ? node : null, on == 2 ? new CanvasLink(from, to) : null, new Vec2(x, y));
        }
      }
    }

    /// the canvas gave nodes places of its own this frame: they had none, or Arrange was asked for
    public bool Arranged { get { unsafe { return NativeArranged(id); } } }

    public List<ulong> SelectedNodes()
    {
      var selected = new List<ulong>();
      unsafe
      {
        int count = NativeSelectedNodeCount(id);
        for (int i = 0; i < count; i++)
        {
          selected.Add(NativeSelectedNode(id, i));
        }
      }
      return selected;
    }

    public List<CanvasLink> SelectedLinks()
    {
      var selected = new List<CanvasLink>();
      unsafe
      {
        int count = NativeSelectedLinkCount(id);
        for (int i = 0; i < count; i++)
        {
          ulong from = 0;
          ulong to = 0;
          NativeSelectedLink(id, i, &from, &to);
          selected.Add(new CanvasLink(from, to));
        }
      }
      return selected;
    }

    public void SelectNode(ulong node, bool add = false) { unsafe { NativeSelectNode(id, node, add); } }
    public void SelectLink(CanvasLink link, bool add = false) { unsafe { NativeSelectLink(id, link.From, link.To, add); } }
    public void ClearSelection() { unsafe { NativeClearSelection(id); } }

    /// where a node is, in the canvas's own space. nothing for a node the canvas has not
    ///  been shown and has been given no place
    public Vec2? NodePosition(ulong node)
    {
      unsafe
      {
        float x = 0f;
        float y = 0f;
        return NativeNodePosition(id, node, &x, &y) ? new Vec2(x, y) : null;
      }
    }

    public Vec2? NodeSize(ulong node)
    {
      unsafe
      {
        float width = 0f;
        float height = 0f;
        return NativeNodeSize(id, node, &width, &height) ? new Vec2(width, height) : null;
      }
    }

    /// a node that has not been shown yet is put there when it is. a node given a place is
    ///  not one the canvas arranges
    public void SetNodePosition(ulong node, Vec2 position)
    {
      unsafe { NativeSetNodePosition(id, node, position.X, position.Y); }
    }

    /// a node's corners on the screen, as the last frame drew it
    public bool NodeRectOnScreen(ulong node, out Vec2 min, out Vec2 max)
    {
      unsafe
      {
        float* rect = stackalloc float[4];
        bool known = NativeNodeRect(id, node, rect);
        min = new Vec2(rect[0], rect[1]);
        max = new Vec2(rect[2], rect[3]);
        return known;
      }
    }

    public Vec2? PinPositionOnScreen(ulong pin)
    {
      unsafe
      {
        float x = 0f;
        float y = 0f;
        return NativePinPosition(id, pin, &x, &y) ? new Vec2(x, y) : null;
      }
    }

    public Vec2 Pan
    {
      get
      {
        ReadView(out Vec2 pan, out _);
        return pan;
      }
    }

    public float Zoom
    {
      get
      {
        ReadView(out _, out float zoom);
        return zoom;
      }
    }

    private void ReadView(out Vec2 pan, out float zoom)
    {
      unsafe
      {
        float x = 0f;
        float y = 0f;
        float z = 1f;
        NativeGetView(id, &x, &y, &z);
        pan = new Vec2(x, y);
        zoom = z;
      }
    }

    public void SetView(Vec2 pan, float zoom) { unsafe { NativeSetView(id, pan.X, pan.Y, zoom); } }
    /// pans and zooms so that every node of the last frame is in view
    public void ShowEverything() { unsafe { NativeShowEverything(id); } }
    /// lays the whole graph out afresh when the frame ends: in columns along its links
    public void Arrange() { unsafe { NativeArrange(id); } }
    public void SetOption(CanvasOption option, bool on) { unsafe { NativeSetOption(id, (int)option, on); } }
  }
}
