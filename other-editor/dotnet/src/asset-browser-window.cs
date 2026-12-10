using System;
using System.Collections.Generic;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// the files of the open project, and the engine's own, by folder: a tree of the folders
  ///  at the side and what is in the open one beside it, as icons or as a list. everything
  ///  it shows it asks the asset database for; what is its own is where it is, what is
  ///  selected in it and how it shows a folder, which it keeps for each project
  [EditorWindow("asset-browser", Title = "Assets", DefaultWidth = 980f, DefaultHeight = 420f)]
  public partial class AssetBrowserWindow : UIWindow
  {
    private enum SortBy
    {
      Name = 0,
      Kind,
      Size,
    }

    /// one thing in the open folder, with the texts it is drawn with: made when the
    ///  folder is read and not each frame
    private sealed class Item
    {
      public Asset Asset = null!;
      public string Name = "";
      /// in a list: where it is below the open folder, for what a search found there
      public string Listed = "";
      /// the name as an icon has room for, and what kind of thing it is
      public string Shown = "";
      public string ShownKind = "";
      public string Kind = "";
      public string Size = "";
      /// what its widget is known by, which is its path: a tool that points at widgets
      ///  from outside finds it by this
      public string Label = "";
      /// where it is on the disk, asked for the first time it is needed
      public string? File;
    }

    private const float kTreeWidth = 220f;
    private const float kSmallestIcon = 48f;
    private const float kLargestIcon = 192f;
    private const float kDefaultIcon = 88f;
    private const float kCellPadding = 6f;
    private const float kMessageSeconds = 6f;
    /// what is kept for the project is written this long after it last changed
    private const float kSaveAfterSeconds = 1.5f;
    /// ImGui's "this window or any window inside it"
    private const int kThisWindowAndItsChildren = 3;
    private const string kFolderPayload = "OTHER_ASSET_BROWSER_FOLDER";
    /// ImGui's flags for a table's column and for its row of headings
    private const int kColumnStretches = 1 << 3;
    private const int kColumnFixed = 1 << 4;
    private const int kHeadingRow = 1;
    private const string kEngineRoot = "engine";

    private static readonly Vec4 kProblem = new(0.95f, 0.75f, 0.35f, 1f);
    /// the kinds the filter offers, in the order it lists them
    private static readonly AssetKind[] kFilterKinds =
    {
      AssetKind.Scene, AssetKind.Prefab, AssetKind.Material, AssetKind.Model, AssetKind.Texture, AssetKind.Animation, AssetKind.AnimationGraph, AssetKind.Audio, AssetKind.Font,
      AssetKind.ScriptFile, AssetKind.ScriptProject, AssetKind.RenderPipeline, AssetKind.InputMap, AssetKind.SurfaceGraph, AssetKind.Declaration,
    };
    private static readonly string[] kind_names = new string[(int)AssetKind.Other + 1];

    /// one row of the tree, with the texts it is drawn with
    private sealed class TreeRow
    {
      public int Root;
      public string Path = "";
      /// what its widget is given: what it says, and after "###" what it is known by
      public string Label = "";
      /// what it is kept open under
      public string Key = "";
      public readonly List<TreeRow> Children = new();
    }

    private readonly List<AssetRoot> roots = new();
    /// the folders of each root by their paths, and the tree made of them
    private readonly List<Dictionary<string, TreeRow>> folders_in = new();
    private readonly List<TreeRow> tree = new();
    private readonly HashSet<string> open_rows = new();
    private readonly List<Item> items = new();
    private readonly HashSet<ulong> selected = new();
    private readonly HashSet<AssetKind> kinds = new();
    /// the path's buttons: what each is given, and the folder it goes to
    private readonly List<(string Label, string Folder)> path_buttons = new();
    private string root_button = "";
    private string kinds_button = "Kinds###asset-kinds";
    private readonly string[] headings = new string[3];
    private string counts = "";
    private string details_summary = "";
    private string details_used = "";

    private bool read;
    private ulong seen_revision;
    private ulong seen_project;
    /// the folder of the project what is kept is kept for. empty with no project open
    private string project_folder = "";
    private EditorState? state;
    private float save_in = -1f;

    private int root;
    private string folder = "";
    private string search = "";
    private bool other_files;
    private bool grid = true;
    private float icon_size = kDefaultIcon;
    private SortBy sort = SortBy.Name;
    private bool descending;

    private bool listing_stale = true;
    private float shown_for_width = -1f;
    private int folder_count;
    private ulong anchor;
    /// what a change made here is to leave selected once the folder is read again
    private string select_path = "";
    /// how far apart the rows of the list are, measured as they are drawn
    private float list_row_height;
    /// the pointer's buttons this frame, asked once and not for every item
    private bool mouse_down;
    private bool right_released;

    /// what is known of the one thing that is selected, read when it is selected
    private bool details_stale = true;
    private Asset? details;
    private string details_written = "";
    private string details_state = "";
    /// how far the engine was with it when that was written
    private AssetLoadState details_load_state = AssetLoadState.NotAnAsset;
    private string details_referrers = "";
    /// what names it is still being read by the database
    private bool details_referrers_wait;

    private string message = "";
    private float message_left;

    protected override void OnInitialize()
    {
      AssetOpeners.Register();
      EngineAssetCreators.Register();
      EngineAssetActions.Register();
    }

    protected override void OnShutdown()
    {
      Keep();
      state?.Save();
      AssetOpeners.Remove();
      EngineAssetCreators.Remove();
      EngineAssetActions.Remove();
    }

    protected override void OnRenderBody()
    {
      if (!Assets.Available)
      {
        UIWidgets.TextDisabled("This editor was started without an asset database: see `asset-database` in its config file.");
        return;
      }

      Follow();
      if (roots.Count == 0)
      {
        UIWidgets.TextDisabled("There are no files to show.");
        return;
      }
      ReadDetails();
      ReadDetailsReferrers();
      mouse_down = UIWidgets.IsMouseDown();
      right_released = UIWidgets.IsMouseReleased(MouseButton.Right);

      bool focused = UIWidgets.IsWindowFocused(kThisWindowAndItsChildren);
      if (focused && !UIWidgets.WantTextInput)
      {
        TakeKeys();
      }

      DrawTopRow();

      Vec2 available = UIWidgets.GetContentRegionAvail();
      float line = UIWidgets.CalcTextSize("M").Y;
      float footer = line + 8f;
      float height = MathF.Max(80f, available.Y - footer);
      float tree_width = MathF.Min(kTreeWidth, MathF.Max(100f, available.X * 0.3f));

      if (UIWidgets.BeginChild("asset-tree", tree_width, height, ChildFlags.Borders | ChildFlags.ResizeX))
      {
        DrawTree();
      }
      UIWidgets.EndChild();
      UIWidgets.SameLine();
      UIWidgets.BeginGroup();
      float details_height = details != null ? line * 3f + 22f : 0f;
      if (UIWidgets.BeginChild("asset-contents", 0f, height - details_height - (details != null ? 4f : 0f), ChildFlags.Borders))
      {
        ReadFolder();
        if (grid)
        {
          DrawGrid();
          DrawContextMenus();
        }
        else
        {
          DrawList();
        }
      }
      UIWidgets.EndChild();
      /// an object of the scene let go over what the folder holds is made a prefab there
      SceneObject? made_of = Widgets.ObjectDropTarget();
      if (made_of != null)
      {
        MakePrefab(made_of);
      }
      if (details != null && UIWidgets.BeginChild("asset-details", 0f, details_height, ChildFlags.Borders))
      {
        DrawDetails();
      }
      if (details != null)
      {
        UIWidgets.EndChild();
      }
      UIWidgets.EndGroup();

      DrawFooter();
      DrawDialogs();

      /// a drag of this window's own ends when the button is let go, taken or not
      if (dragged.Count > 0 && !mouse_down)
      {
        dragged.Clear();
      }
      KeepWhenDue();
    }

    /// reads again what changes without this window changing it: the roots and their
    ///  folders when the database says the disk changed, and what is kept when another
    ///  project is open
    private void Follow()
    {
      ulong revision = Assets.Revision;
      ulong project = Project.Revision;
      if (read && revision == seen_revision && project == seen_project)
      {
        return;
      }
      read = true;
      seen_revision = revision;
      seen_project = project;

      List<AssetRoot> now_roots = Assets.Roots();
      string now_folder = "";
      foreach (AssetRoot of in now_roots)
      {
        if (of.Name != kEngineRoot)
        {
          now_folder = of.Folder;
          break;
        }
      }
      bool another_project = now_folder != project_folder;
      if (another_project)
      {
        Keep();
        state?.Save();
      }

      roots.Clear();
      roots.AddRange(now_roots);
      folders_in.Clear();
      tree.Clear();
      foreach (AssetRoot of in roots)
      {
        string said = of.Name == kEngineRoot ? (of.Writable ? "engine  (can be changed)" : "engine  (read-only)") : of.Name;
        var top = new TreeRow { Root = of.Index, Label = $"{said}###tree:{RowOf(of.Index, "")}", Key = RowOf(of.Index, "") };
        var by_path = new Dictionary<string, TreeRow> { [""] = top };
        /// in the order of their paths, so a folder comes after the one it is in
        foreach (Asset found in Assets.Folders(of.Index))
        {
          var row = new TreeRow { Root = of.Index, Path = found.Path, Label = $"{found.Name}###tree:{RowOf(of.Index, found.Path)}", Key = RowOf(of.Index, found.Path) };
          by_path[found.Path] = row;
          if (by_path.TryGetValue(found.Folder, out TreeRow? parent))
          {
            parent.Children.Add(row);
          }
        }
        folders_in.Add(by_path);
        tree.Add(top);
      }

      if (another_project)
      {
        project_folder = now_folder;
        state = now_folder.Length > 0 ? EditorState.Open(now_folder, "asset-browser") : null;
        Restore();
      }

      /// the folder that was open may have gone: the nearest one above it that is there
      if (root >= roots.Count)
      {
        root = 0;
        folder = "";
      }
      while (folder.Length > 0 && !HasFolder(root, folder))
      {
        folder = ParentOf(folder);
      }
      SplitPath();
      listing_stale = true;
      details_stale = true;
    }

    private bool HasFolder(int in_root, string path)
    {
      return in_root >= 0 && in_root < folders_in.Count && folders_in[in_root].ContainsKey(path);
    }

    private static string ParentOf(string path)
    {
      int slash = path.LastIndexOf('/');
      return slash < 0 ? "" : path.Substring(0, slash);
    }

    private static string NameOf(string path)
    {
      int slash = path.LastIndexOf('/');
      return slash < 0 ? path : path.Substring(slash + 1);
    }

    private static string RowOf(int in_root, string path) => in_root + "|" + path;

    private void SplitPath()
    {
      root_button = root < roots.Count ? $"{roots[root].Name}###path:" : "###path:";
      path_buttons.Clear();
      if (folder.Length == 0)
      {
        return;
      }
      string so_far = "";
      foreach (string part in folder.Split('/'))
      {
        so_far = so_far.Length == 0 ? part : so_far + "/" + part;
        path_buttons.Add(($"{part}###path:{so_far}", so_far));
      }
    }

    /// makes a folder the one that is open, and opens the rows of the tree down to it
    private void GoTo(int to_root, string to_folder)
    {
      if (to_root < 0 || to_root >= roots.Count || !HasFolder(to_root, to_folder))
      {
        return;
      }
      root = to_root;
      folder = to_folder;
      SplitPath();
      for (string above = to_folder; above.Length > 0;)
      {
        above = ParentOf(above);
        open_rows.Add(RowOf(to_root, above));
      }
      selected.Clear();
      details_stale = true;
      listing_stale = true;
      Changed();
    }

    /// what is kept for the project changed: written in a moment
    private void Changed()
    {
      save_in = kSaveAfterSeconds;
    }

    private void Keep()
    {
      if (state == null)
      {
        return;
      }
      state.Set("root", root >= 0 && root < roots.Count ? roots[root].Name : "");
      state.Set("folder", folder);
      state.Set("view", grid ? "icons" : "list");
      state.Set("icon-size", icon_size);
      state.Set("sort", sort.ToString().ToLowerInvariant());
      state.Set("sort-descending", descending);
      state.Set("other-files", other_files);
      state.SetList("open", open_rows);
    }

    private void KeepWhenDue()
    {
      if (save_in < 0f)
      {
        return;
      }
      save_in -= Time.UnscaledDeltaTime;
      if (save_in < 0f)
      {
        Keep();
        state?.Save();
      }
    }

    private void Restore()
    {
      open_rows.Clear();
      selected.Clear();
      root = 0;
      folder = "";
      if (state == null)
      {
        open_rows.Add(RowOf(0, ""));
        return;
      }

      string kept_root = state.Get("root");
      for (int i = 0; i < roots.Count; i++)
      {
        if (roots[i].Name == kept_root)
        {
          root = i;
        }
      }
      folder = state.Get("folder");
      grid = state.Get("view", "icons") != "list";
      icon_size = Math.Clamp(state.Get("icon-size", kDefaultIcon), kSmallestIcon, kLargestIcon);
      sort = Enum.TryParse(state.Get("sort", "name"), true, out SortBy kept_sort) && Enum.IsDefined(kept_sort) ? kept_sort : SortBy.Name;
      descending = state.Get("sort-descending", false);
      other_files = state.Get("other-files", false);
      foreach (string row in state.GetList("open"))
      {
        open_rows.Add(row);
      }
      if (open_rows.Count == 0)
      {
        open_rows.Add(RowOf(0, ""));
      }
    }

    private void TakeKeys()
    {
      if (UIWidgets.Shortcut(Key.Delete))
      {
        AskDelete(SelectedAssets());
      }
      else if (UIWidgets.Shortcut(Key.F2))
      {
        if (details != null)
        {
          AskRename(details);
        }
      }
      else if (UIWidgets.Shortcut(Key.Enter))
      {
        if (details != null)
        {
          Open(details);
        }
      }
    }

    private List<Asset> SelectedAssets()
    {
      var assets = new List<Asset>();
      foreach (Item item in items)
      {
        if (selected.Contains(item.Asset.Id))
        {
          assets.Add(item.Asset);
        }
      }
      return assets;
    }

    /// the path as buttons to go up by, and beside it what asks for less than the whole
    ///  folder and how the folder is shown
    private void DrawTopRow()
    {
      AssetRoot at = roots[root];
      if (UIWidgets.SmallButton(root_button))
      {
        GoTo(root, "");
        return;
      }
      FolderDropTarget(root, "");
      for (int i = 0; i < path_buttons.Count; i++)
      {
        UIWidgets.SameLine(0f, 2f);
        UIWidgets.TextDisabled("/");
        UIWidgets.SameLine(0f, 2f);
        if (UIWidgets.SmallButton(path_buttons[i].Label))
        {
          GoTo(root, path_buttons[i].Folder);
          return;
        }
        FolderDropTarget(root, path_buttons[i].Folder);
      }
      if (!at.Writable)
      {
        UIWidgets.SameLine();
        UIWidgets.TextDisabled("(read-only)");
      }

      /// what a right click on the folder also has under New, for whoever does not right click
      UIWidgets.BeginDisabled(!at.Writable);
      if (UIWidgets.Button("+###asset-new"))
      {
        UIWidgets.OpenPopup("asset-new-popup");
      }
      UIWidgets.EndDisabled();
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip("Make something new in this folder");
      }
      if (UIWidgets.BeginPopup("asset-new-popup"))
      {
        DrawNewItems();
        UIWidgets.EndPopup();
      }
      UIWidgets.SameLine();
      UIWidgets.SetNextItemWidth(200f);
      if (UIWidgets.InputTextWithHint("###asset-search", "search here and below", ref search, 128))
      {
        listing_stale = true;
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button(kinds_button))
      {
        UIWidgets.OpenPopup("asset-kinds-popup");
      }
      DrawKindsPopup();
      UIWidgets.SameLine();
      /// one small button changes between the two views: it says which it changes to
      if (UIWidgets.Button(grid ? "List###asset-view" : "Icons###asset-view"))
      {
        grid = !grid;
        Changed();
      }
      if (UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip(grid ? "Show the folder as a list" : "Show the folder as icons");
      }
      if (grid)
      {
        UIWidgets.SameLine();
        UIWidgets.SetNextItemWidth(110f);
        int size = (int)icon_size;
        if (UIWidgets.SliderInt("###asset-icon-size", ref size, (int)kSmallestIcon, (int)kLargestIcon))
        {
          icon_size = size;
          shown_for_width = -1f;
          Changed();
        }
        if (UIWidgets.IsItemHovered())
        {
          UIWidgets.SetTooltip("How large the icons are");
        }
      }
      if (search.Length > 0 || kinds.Count > 0)
      {
        UIWidgets.SameLine();
        if (UIWidgets.Button("Clear###asset-clear"))
        {
          search = "";
          kinds.Clear();
          KindsChanged();
        }
      }
    }

    private void DrawKindsPopup()
    {
      if (!UIWidgets.BeginPopup("asset-kinds-popup"))
      {
        return;
      }
      UIWidgets.TextDisabled("Show only");
      foreach (AssetKind kind in kFilterKinds)
      {
        bool on = kinds.Contains(kind);
        if (UIWidgets.Checkbox($"{KindName(kind)}###kind:{kind}", ref on))
        {
          if (on)
          {
            kinds.Add(kind);
          }
          else
          {
            kinds.Remove(kind);
          }
          KindsChanged();
        }
      }
      UIWidgets.Separator();
      if (UIWidgets.Checkbox("Files of no kind the engine knows###kind:other", ref other_files))
      {
        listing_stale = true;
        Changed();
      }
      UIWidgets.EndPopup();
    }

    private void KindsChanged()
    {
      kinds_button = kinds.Count == 0 ? "Kinds###asset-kinds" : $"Kinds ({kinds.Count})###asset-kinds";
      listing_stale = true;
    }

    private static string KindName(AssetKind kind)
    {
      int index = (int)kind;
      return kind_names[index] ??= kind == AssetKind.Other ? "File" : Assets.KindName(kind);
    }

    private void DrawTree()
    {
      foreach (TreeRow top in tree)
      {
        DrawTreeRow(top);
      }
    }

    private void DrawTreeRow(TreeRow row)
    {
      TreeNodeFlags flags = TreeNodeFlags.OpenOnArrow | TreeNodeFlags.OpenOnDoubleClick | TreeNodeFlags.SpanAvailWidth;
      if (row.Children.Count == 0)
      {
        flags |= TreeNodeFlags.Leaf;
      }
      if (row.Root == root && row.Path == folder)
      {
        flags |= TreeNodeFlags.Selected;
      }

      /// which rows are open is this window's, so that it is kept and follows the folder
      UIWidgets.SetNextItemOpen(open_rows.Contains(row.Key), Condition.Always);
      bool open = UIWidgets.TreeNodeEx(row.Label, flags);
      bool toggled = UIWidgets.IsItemToggledOpen();
      if (toggled)
      {
        if (!open_rows.Remove(row.Key))
        {
          open_rows.Add(row.Key);
        }
        Changed();
      }
      else if (UIWidgets.IsItemClicked())
      {
        GoTo(row.Root, row.Path);
      }
      FolderDropTarget(row.Root, row.Path);

      if (open)
      {
        foreach (TreeRow child in row.Children)
        {
          DrawTreeRow(child);
        }
        UIWidgets.TreePop();
      }
    }

    /// what the open folder has, as it is asked for, in the order it is shown in. read
    ///  when the folder, the question or the disk changed, and not each frame
    private void ReadFolder()
    {
      if (!listing_stale)
      {
        return;
      }
      listing_stale = false;
      string text = search.Trim();

      var asked = new AssetKind[kinds.Count];
      kinds.CopyTo(asked);
      AssetListing listing = other_files ? AssetListing.OtherFiles : AssetListing.None;
      if (text.Length > 0 || kinds.Count > 0)
      {
        /// what is asked for by name or by kind is looked for in the folder and in
        ///  everything below it. folders are found by name too, unless it is a kind of
        ///  file that is asked for
        listing |= AssetListing.Recursive | (kinds.Count == 0 ? AssetListing.Folders : AssetListing.None);
      }
      else
      {
        listing |= AssetListing.Folders;
      }
      List<Asset> found = Assets.Query(root, folder, text, listing, asked);
      found.Sort(Compare);

      items.Clear();
      folder_count = 0;
      bool below = text.Length > 0 || kinds.Count > 0;
      foreach (Asset asset in found)
      {
        if (asset.IsFolder)
        {
          folder_count++;
        }
        /// what a search finds below the folder is told apart, in a list, by where it is
        string listed = below && asset.Folder.Length > folder.Length ? asset.Path.Substring(folder.Length == 0 ? 0 : folder.Length + 1) : asset.Name;
        items.Add(new Item
        {
          Asset = asset,
          Name = asset.Name,
          Listed = listed,
          Kind = asset.IsFolder ? "Folder" : KindName(asset.Kind),
          Size = asset.IsFolder ? "" : SizeText(asset.Size),
          Label = "###asset:" + asset.Path,
        });
      }
      shown_for_width = -1f;

      /// what was selected stays selected while it is still shown
      var shown = new HashSet<ulong>();
      foreach (Item item in items)
      {
        shown.Add(item.Asset.Id);
      }
      selected.IntersectWith(shown);
      if (select_path.Length > 0)
      {
        bool is_shown = false;
        foreach (Item item in items)
        {
          if (item.Asset.Path == select_path)
          {
            selected.Clear();
            selected.Add(item.Asset.Id);
            anchor = item.Asset.Id;
            is_shown = true;
          }
        }
        /// what was just made is shown, whatever it is: a project's own things to make
        ///  write files of no kind the engine knows, and those are hidden until asked for
        if (!is_shown && !other_files && root >= 0 && root < roots.Count && System.IO.File.Exists(System.IO.Path.Combine(roots[root].Folder, select_path)))
        {
          other_files = true;
          listing_stale = true;
          Changed();
        }
        else
        {
          select_path = "";
        }
      }
      details_stale = true;

      headings[0] = Heading("Name", SortBy.Name);
      headings[1] = Heading("Kind", SortBy.Kind);
      headings[2] = Heading("Size", SortBy.Size);
    }

    private string Heading(string name, SortBy by)
    {
      string arrow = sort != by ? "" : descending ? "  v" : "  ^";
      return $"{name}{arrow}###asset-sort:{name}";
    }

    private int Compare(Asset a, Asset b)
    {
      /// folders come first whatever the order is
      if (a.IsFolder != b.IsFolder)
      {
        return a.IsFolder ? -1 : 1;
      }
      int order = sort switch
      {
        SortBy.Kind => string.Compare(KindName(a.Kind), KindName(b.Kind), StringComparison.OrdinalIgnoreCase),
        SortBy.Size => a.Size.CompareTo(b.Size),
        _ => 0,
      };
      if (order == 0)
      {
        order = string.Compare(a.Path, b.Path, StringComparison.OrdinalIgnoreCase);
      }
      return descending ? -order : order;
    }

    private static string SizeText(ulong bytes)
    {
      if (bytes < 1024)
      {
        return $"{bytes} B";
      }
      if (bytes < 1024 * 1024)
      {
        return $"{bytes / 1024.0:0.#} KB";
      }
      return $"{bytes / (1024.0 * 1024.0):0.#} MB";
    }

    private void DrawGrid()
    {
      if (items.Count == 0)
      {
        DrawNothing();
        return;
      }

      float line = UIWidgets.CalcTextSize("M").Y;
      float letter = MathF.Max(1f, UIWidgets.CalcTextSize("MMMMMMMMMM").X / 10f);
      float cell_width = icon_size + kCellPadding * 2f;
      float cell_height = icon_size + line + kCellPadding * 3f;
      const float spacing = 6f;
      float available = UIWidgets.GetContentRegionAvail().X;
      int columns = Math.Max(1, (int)((available + spacing) / (cell_width + spacing)));
      int rows = (items.Count + columns - 1) / columns;
      float row_height = cell_height + spacing;

      /// a name as long as its icon is wide. made again when the icons change size
      if (shown_for_width != cell_width)
      {
        shown_for_width = cell_width;
        int fits = Math.Max(3, (int)(cell_width / letter));
        int kind_fits = Math.Max(1, (int)((icon_size - 4f) / letter));
        foreach (Item item in items)
        {
          item.Shown = item.Name.Length <= fits ? item.Name : item.Name.Substring(0, fits - 2) + "..";
          item.ShownKind = item.Kind.Length <= kind_fits ? item.Kind : item.Kind.Substring(0, kind_fits);
        }
      }

      /// only the rows that are on the screen are drawn: a folder of thousands of files
      ///  costs what a screen of them does
      float scroll = UIWidgets.ScrollY;
      float visible = UIWidgets.GetWindowSize().Y;
      int first = Math.Max(0, (int)(scroll / row_height) - 1);
      int last = Math.Min(rows - 1, (int)((scroll + visible) / row_height) + 1);
      Vec2 origin = UIWidgets.CursorPos;
      for (int row = first; row <= last; row++)
      {
        for (int column = 0; column < columns; column++)
        {
          int index = row * columns + column;
          if (index >= items.Count)
          {
            break;
          }
          var at = new Vec2(origin.X + column * (cell_width + spacing), origin.Y + row * row_height);
          DrawCell(index, at, cell_width, cell_height, letter, line);
        }
      }
      /// the rows that were not drawn still take their room, for the scroll bar
      UIWidgets.CursorPos = new Vec2(origin.X, origin.Y + rows * row_height);
      UIWidgets.Dummy(1f, 1f);
    }

    private void DrawCell(int index, Vec2 at, float width, float height, float letter, float line)
    {
      Item item = items[index];
      UIWidgets.CursorPos = at;
      bool clicked = UIWidgets.Selectable(item.Label, selected.Contains(item.Asset.Id), SelectableFlags.AllowDoubleClick | SelectableFlags.AllowOverlap, new Vec2(width, height));
      Interact(index, clicked);

      /// what the item looks like is drawn over it: a texture, a material and a model
      ///  are each a picture, and anything else, or one whose picture is not made yet,
      ///  a plain tile that says what kind of thing it is
      var icon_at = new Vec2(at.X + kCellPadding, at.Y + kCellPadding);
      UITexture picture = default;
      bool drawn = false;
      if (!item.Asset.IsFolder)
      {
        if (item.Asset.Kind == AssetKind.Texture)
        {
          picture = Thumbnails.Of(item.File ??= item.Asset.File, item.Asset.Modified, out _);
        }
        else if (Thumbnails.IsDrawn(item.Asset.Kind))
        {
          picture = Thumbnails.OfDrawn(item.File ??= item.Asset.File, item.Asset.Modified, out _);
          drawn = true;
        }
      }
      UIWidgets.CursorPos = icon_at;
      if (picture.IsValid)
      {
        float scale = MathF.Min(icon_size / picture.Width, icon_size / picture.Height);
        var size = new Vec2(MathF.Max(1f, picture.Width * scale), MathF.Max(1f, picture.Height * scale));
        UIWidgets.CursorPos = new Vec2(icon_at.X + (icon_size - size.X) * 0.5f, icon_at.Y + (icon_size - size.Y) * 0.5f);
        /// a picture the engine drew has its first row at the bottom, and one read from
        ///  an image file at the top
        if (drawn)
        {
          Textures.Image(picture, size);
        }
        else
        {
          Textures.Image(picture, size, new Vec2(0f, 0f), new Vec2(1f, 1f));
        }
      }
      else
      {
        /// an empty bar is a frame in the theme's colours that takes no clicks: a button
        ///  here, even a disabled one, would take them from the item under it
        UIWidgets.ProgressBar(0f, icon_size, icon_size, " ");
        UIWidgets.CursorPos = new Vec2(icon_at.X + (icon_size - item.ShownKind.Length * letter) * 0.5f, icon_at.Y + (icon_size - line) * 0.5f);
        UIWidgets.TextDisabled(item.ShownKind);
      }

      float name_width = item.Shown.Length * letter;
      UIWidgets.CursorPos = new Vec2(at.X + MathF.Max(0f, (width - name_width) * 0.5f), at.Y + kCellPadding * 2f + icon_size);
      UIWidgets.Text(item.Shown);
    }

    private void DrawList()
    {
      if (!UIWidgets.BeginTable("asset-list", 3, TableFlags.RowBg | TableFlags.Resizable | TableFlags.BordersInnerV | TableFlags.ScrollY))
      {
        return;
      }
      UIWidgets.TableSetupScrollFreeze(0, 1);
      UIWidgets.TableSetupColumn("Name", kColumnStretches);
      UIWidgets.TableSetupColumn("Kind", kColumnFixed, 130f);
      UIWidgets.TableSetupColumn("Size", kColumnFixed, 90f);

      /// a click on a heading sorts by it, and again the other way round
      UIWidgets.TableNextRow(kHeadingRow);
      DrawHeading(0, SortBy.Name);
      DrawHeading(1, SortBy.Kind);
      DrawHeading(2, SortBy.Size);

      /// only the rows on the screen are drawn. how far apart rows are is the theme's:
      ///  it is measured from the rows that are drawn, and guessed until then
      if (list_row_height <= 0f)
      {
        list_row_height = UIWidgets.CalcTextSize("M").Y + 4f;
      }
      float row_height = list_row_height;
      float first_row_at = 0f;
      float scroll = UIWidgets.ScrollY;
      float visible = UIWidgets.GetWindowSize().Y;
      int first = Math.Max(0, (int)(scroll / row_height) - 2);
      int last = Math.Min(items.Count - 1, (int)((scroll + visible) / row_height) + 2);
      if (first > 0)
      {
        UIWidgets.TableNextRow(0, first * row_height);
      }
      for (int index = first; index <= last; index++)
      {
        Item item = items[index];
        UIWidgets.TableNextRow();
        UIWidgets.TableSetColumnIndex(0);
        bool clicked = UIWidgets.Selectable(item.Label, selected.Contains(item.Asset.Id), SelectableFlags.SpanAllColumns | SelectableFlags.AllowDoubleClick | SelectableFlags.AllowOverlap);
        if (index == first)
        {
          first_row_at = UIWidgets.ItemRectMin.Y;
        }
        else if (index == first + 1)
        {
          float measured = UIWidgets.ItemRectMin.Y - first_row_at;
          list_row_height = measured > 1f ? measured : list_row_height;
        }
        Interact(index, clicked);
        UIWidgets.SameLine(0f, 0f);
        UIWidgets.Text(item.Listed);
        UIWidgets.TableSetColumnIndex(1);
        UIWidgets.TextDisabled(item.Kind);
        UIWidgets.TableSetColumnIndex(2);
        UIWidgets.TextDisabled(item.Size);
      }
      if (last < items.Count - 1)
      {
        UIWidgets.TableNextRow(0, (items.Count - 1 - last) * row_height);
      }
      if (items.Count == 0)
      {
        UIWidgets.TableNextRow();
        UIWidgets.TableSetColumnIndex(0);
        DrawNothing();
      }
      /// the table scrolls in a window of its own, and a menu belongs to the window it
      ///  was asked for in
      DrawContextMenus();
      UIWidgets.EndTable();
    }

    private void DrawHeading(int column, SortBy by)
    {
      UIWidgets.TableSetColumnIndex(column);
      if (UIWidgets.Selectable(headings[column]))
      {
        descending = sort == by && !descending;
        sort = by;
        listing_stale = true;
        Changed();
      }
    }

    private void DrawNothing()
    {
      UIWidgets.TextDisabled(search.Trim().Length > 0 || kinds.Count > 0 ? "Nothing here is what was asked for." : "This folder is empty.");
    }

    /// what a click, a double click, a drag and a right click do to the item that was just
    ///  drawn, the same in either view
    private void Interact(int index, bool clicked)
    {
      Item item = items[index];
      if (clicked)
      {
        if (UIWidgets.IsMouseDoubleClicked())
        {
          Open(item.Asset);
          return;
        }
        Select(index);
      }

      /// only the item the pointer holds is asked whether it is being dragged
      if (mouse_down && UIWidgets.IsItemActive())
      {
        bool dragging = item.Asset.IsFolder ? FolderDragSource(item) : Widgets.AssetDragSource(item.Asset);
        /// a file of no kind the engine knows is nothing to an asset field: it is
        ///  dragged as a folder is, to be moved
        if (!dragging && !item.Asset.IsFolder && item.Asset.Kind == AssetKind.Other)
        {
          dragging = FolderDragSource(item);
        }
        if (dragging && dragged.Count == 0)
        {
          /// one of several that are selected takes the others with it
          if (selected.Contains(item.Asset.Id))
          {
            dragged.AddRange(SelectedAssets());
          }
          else
          {
            dragged.Add(item.Asset);
          }
        }
      }
      if (item.Asset.IsFolder)
      {
        FolderDropTarget(item.Asset.Root, item.Asset.Path);
      }

      if (right_released && UIWidgets.IsItemHovered())
      {
        /// a right click on something that is not selected selects it alone
        if (!selected.Contains(item.Asset.Id))
        {
          selected.Clear();
          selected.Add(item.Asset.Id);
          anchor = item.Asset.Id;
          details_stale = true;
        }
        menu_for = item.Asset;
        menu_asked = true;
      }
    }

    private bool FolderDragSource(Item item)
    {
      if (!UIWidgets.BeginDragDropSource())
      {
        return false;
      }
      UIWidgets.SetDragDropPayload(kFolderPayload, IntPtr.Zero, 0);
      UIWidgets.Text(item.Name);
      UIWidgets.EndDragDropSource();
      return true;
    }

    /// after an item that stands for a folder: what this window is dragging is moved into
    ///  the folder when it is let go there
    private void FolderDropTarget(int to_root, string to_folder)
    {
      /// asked only while something of this window's is in the air
      if (dragged.Count == 0 || !UIWidgets.BeginDragDropTarget())
      {
        return;
      }
      bool dropped = UIWidgets.AcceptDragDropPayload(Widgets.kAssetPayload) != null || UIWidgets.AcceptDragDropPayload(kFolderPayload) != null;
      UIWidgets.EndDragDropTarget();
      if (dropped)
      {
        AskMove(new List<Asset>(dragged), to_root, to_folder);
        dragged.Clear();
      }
    }

    private void Select(int index)
    {
      ulong id = items[index].Asset.Id;
      KeyMods mods = UIWidgets.KeyMods;
      int from = mods.HasFlag(KeyMods.Shift) ? items.FindIndex(item => item.Asset.Id == anchor) : -1;
      if (from >= 0)
      {
        /// everything between the one last clicked and this one
        if (!mods.HasFlag(KeyMods.Ctrl))
        {
          selected.Clear();
        }
        for (int i = Math.Min(from, index); i <= Math.Max(from, index); i++)
        {
          selected.Add(items[i].Asset.Id);
        }
      }
      else if (mods.HasFlag(KeyMods.Ctrl))
      {
        if (!selected.Remove(id))
        {
          selected.Add(id);
        }
        anchor = id;
      }
      else
      {
        selected.Clear();
        selected.Add(id);
        anchor = id;
      }
      details_stale = true;
    }

    /// a folder is gone into; a file is opened in the editor for its kind
    private void Open(Asset asset)
    {
      if (asset.IsFolder)
      {
        search = "";
        GoTo(asset.Root, asset.Path);
        return;
      }
      Say(AssetEditors.Open(asset));
    }

    /// what is known of the one thing that is selected: read when it is selected, since
    ///  what refers to it is read from the project's scenes and materials
    private void ReadDetails()
    {
      /// a load that ends or fails while the thing stays selected is shown as it does
      if (!details_stale && details != null && !details.IsFolder && Assets.LoadStateOf(details) != details_load_state)
      {
        details_stale = true;
      }
      if (!details_stale)
      {
        return;
      }
      details_stale = false;
      ulong one = 0;
      if (selected.Count == 1)
      {
        foreach (ulong id in selected)
        {
          one = id;
        }
      }
      details = one != 0 ? Assets.Get(one) : null;
      int files = items.Count - folder_count;
      counts = $"{folder_count} folder{(folder_count == 1 ? "" : "s")}, {files} file{(files == 1 ? "" : "s")}";
      if (selected.Count > 1)
      {
        counts += $"; {selected.Count} selected";
      }
      if (details == null)
      {
        return;
      }
      details_summary = details.IsFolder ? "Folder" : $"{KindName(details.Kind)}, {SizeText(details.Size)}";

      details_written = details.Written;
      details_load_state = details.IsFolder ? AssetLoadState.NotAnAsset : Assets.LoadStateOf(details);
      details_state = details.IsFolder ? "" : details_load_state switch
      {
        AssetLoadState.NotAnAsset => "The engine has not been asked for it.",
        AssetLoadState.Loaded => "Loaded.",
        AssetLoadState.Loading => "Loading.",
        AssetLoadState.Failed => "It could not be loaded.",
        AssetLoadState.Unloaded => "Unloaded.",
        _ => "Being loaded again.",
      };
      details_referrers = "";
      details_referrers_wait = true;
      details_used = details_state.Length == 0 ? "Looking for what names it..." : details_state + "  Looking for what names it...";
    }

    /// what names the selected thing is asked for until the database has read the
    ///  project's scenes and materials: it reads them a file a frame, so no frame waits
    private void ReadDetailsReferrers()
    {
      if (!details_referrers_wait || details == null)
      {
        return;
      }
      if (Assets.TryReferrersOf(details, out List<Asset> referrers))
      {
        details_referrers_wait = false;
        details_referrers = ReferrersText(referrers, 4);
        string used = details_referrers.Length == 0 ? "No scene or material names it." : "Named by " + details_referrers + ".";
        details_used = details_state.Length == 0 ? used : details_state + "  " + used;
      }
    }

    private static string ReferrersText(List<Asset> referrers, int most)
    {
      if (referrers.Count == 0)
      {
        return "";
      }
      var names = new List<string>();
      for (int i = 0; i < referrers.Count && i < most; i++)
      {
        names.Add(referrers[i].Name);
      }
      string text = string.Join(", ", names);
      return referrers.Count > most ? $"{text} and {referrers.Count - most} more" : text;
    }

    private void DrawDetails()
    {
      Asset shown = details!;
      UIWidgets.Text(shown.Name);
      UIWidgets.SameLine();
      UIWidgets.TextDisabled(details_summary);
      UIWidgets.SameLine();
      if (UIWidgets.SmallButton("Copy Path###asset-copy-path"))
      {
        UIWidgets.ClipboardText = details_written;
      }
      UIWidgets.TextDisabled(details_written);
      UIWidgets.TextDisabled(details_used);
    }

    private void DrawFooter()
    {
      if (message_left > 0f)
      {
        message_left -= Time.UnscaledDeltaTime;
        UIWidgets.TextColored(kProblem, message);
        return;
      }
      UIWidgets.TextDisabled(counts);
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
