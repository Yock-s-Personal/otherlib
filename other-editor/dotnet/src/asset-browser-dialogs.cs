using System;
using System.Collections.Generic;
using Other.UI;

namespace Other.Editor
{
  /// what the browser does to files: its menus, and the questions it asks before a file is
  ///  renamed, moved or taken away. nothing that names a file is written again, so each
  ///  question says what names it
  public partial class AssetBrowserWindow
  {
    private enum Dialog
    {
      None = 0,
      Rename,
      Delete,
      Move,
      /// something made in a folder: a folder, or what dialog_creator makes
      New,
    }

    /// the most names a question lists before it says how many more there are
    private const int kNamesListed = 8;

    /// what this window is dragging now, to be moved if it is let go on a folder
    private readonly List<Asset> dragged = new();

    private Asset? menu_for;
    private bool menu_asked;

    private Dialog dialog = Dialog.None;
    private bool dialog_opens;
    private readonly List<Asset> dialog_assets = new();
    private List<Asset> dialog_referrers = new();
    /// what a New makes. null for a folder, which is the browser's own to make
    private AssetCreator? dialog_creator;
    /// what is typed in it
    private string dialog_name = "";
    /// where what is moved goes, and where a folder is made
    private int dialog_root;
    private string dialog_folder = "";

    /// in the window the items are drawn in: the menu of the item that was right clicked,
    ///  and the menu of the folder for a right click on nothing
    private void DrawContextMenus()
    {
      if (menu_asked)
      {
        menu_asked = false;
        UIWidgets.OpenPopup("asset-item-menu");
      }
      if (UIWidgets.BeginPopup("asset-item-menu"))
      {
        if (menu_for != null)
        {
          DrawItemMenu(menu_for);
        }
        UIWidgets.EndPopup();
      }
      if (UIWidgets.BeginPopupContextWindow("asset-folder-menu", PopupFlags.MouseButtonRight | PopupFlags.NoOpenOverItems))
      {
        DrawFolderMenu();
        UIWidgets.EndPopup();
      }
    }

    private void DrawItemMenu(Asset asset)
    {
      bool writable = roots[asset.Root].Writable;
      if (selected.Count <= 1)
      {
        if (asset.IsFolder)
        {
          if (UIWidgets.MenuItem("Open"))
          {
            Open(asset);
          }
        }
        else
        {
          AssetEditor? editor = AssetEditors.For(asset.Kind);
          if (UIWidgets.MenuItem(editor?.Label ?? "Open", "Enter", false, editor != null))
          {
            Open(asset);
          }
        }
        if (UIWidgets.MenuItem("Show in File Explorer"))
        {
          Shell.ShowInFileExplorer(asset.File);
        }
        if (UIWidgets.MenuItem("Copy Path"))
        {
          UIWidgets.ClipboardText = asset.Written;
        }
        if (!asset.IsFolder)
        {
          /// a scene is tried again by its project, and the C# project by a rebuild
          AssetLoadState state = Assets.LoadStateOf(asset);
          bool by_file = asset.Kind != AssetKind.Scene && asset.Kind != AssetKind.ScriptProject;
          if (UIWidgets.MenuItem("Load Again", "", false, by_file && (state == AssetLoadState.Loaded || state == AssetLoadState.Failed)))
          {
            LoadRecovery.LoadAgain(asset.File);
            details_stale = true;
          }
          DrawActions(asset);
        }
        UIWidgets.Separator();
        if (UIWidgets.MenuItem("Rename...", "F2", false, writable))
        {
          AskRename(asset);
        }
      }
      if (UIWidgets.MenuItem(selected.Count > 1 ? $"Delete {selected.Count} Items..." : "Delete...", "Del", false, writable))
      {
        AskDelete(SelectedAssets());
      }
    }

    /// what is registered with AssetActions for that file: the editor's own for its kind,
    ///  and anything a project adds
    private void DrawActions(Asset asset)
    {
      List<AssetAction> actions = AssetActions.For(asset);
      if (actions.Count > 0)
      {
        UIWidgets.Separator();
        DrawActions(asset, actions, "");
      }
    }

    /// the actions whose menu begins with prefix: an item for each that has no '/' after
    ///  it, and a menu for each name before a further '/', where the first of it is
    private void DrawActions(Asset asset, List<AssetAction> actions, string prefix)
    {
      var menus = new HashSet<string>();
      foreach (AssetAction action in actions)
      {
        if (!action.Menu.StartsWith(prefix, StringComparison.Ordinal))
        {
          continue;
        }
        string rest = action.Menu.Substring(prefix.Length);
        int slash = rest.IndexOf('/');
        if (slash < 0)
        {
          if (UIWidgets.MenuItem(rest))
          {
            /// what it wrote, if it wrote, is in the database before the folder is next drawn
            if (Say(action.Run(asset)))
            {
              Assets.Refresh();
            }
            details_stale = true;
          }
          continue;
        }
        string menu = rest.Substring(0, slash);
        if (menus.Add(menu) && UIWidgets.BeginMenu(menu))
        {
          DrawActions(asset, actions, prefix + menu + "/");
          UIWidgets.EndMenu();
        }
      }
    }

    private void DrawFolderMenu()
    {
      AssetRoot at = roots[root];
      if (UIWidgets.BeginMenu("New", at.Writable))
      {
        DrawNewItems();
        UIWidgets.EndMenu();
      }
      if (UIWidgets.MenuItem("Show in File Explorer"))
      {
        Shell.ShowInFileExplorer(System.IO.Path.Combine(at.Folder, folder));
      }
      if (UIWidgets.MenuItem("Look at the Disk Again"))
      {
        Assets.Refresh();
      }
      if (!at.Writable)
      {
        UIWidgets.Separator();
        UIWidgets.TextDisabled("The engine's own files are not changed from here.");
        UIWidgets.TextDisabled("`edit-engine-resources` in the editor's config lets them be.");
      }
    }

    /// what can be made in the folder that is shown: a folder, then all that is registered
    ///  with AssetCreators, which is the editor's own kinds and anything a project adds
    private void DrawNewItems()
    {
      if (UIWidgets.MenuItem("Folder..."))
      {
        AskNew(null);
      }
      IReadOnlyList<AssetCreator> all = AssetCreators.All;
      if (all.Count > 0)
      {
        UIWidgets.Separator();
        DrawCreators(all, "");
      }
      /// what is not made here comes in as a file: a texture, a model, a sound, a font
      UIWidgets.Separator();
      if (UIWidgets.MenuItem("Import..."))
      {
        AskImport();
      }
    }

    /// asks the system for a file, which is copied into the folder that is shown now
    private void AskImport()
    {
      if (root < 0 || root >= roots.Count || !roots[root].Writable)
      {
        Say("Nothing is brought in here: this folder is not the project's to write.");
        return;
      }
      string into_root = roots[root].Folder;
      string into = folder;
      if (!Dialogs.PickFile(picked => Import(picked, into_root, into)))
      {
        Say("There is nothing to show a file dialog with.");
      }
    }

    /// the answer comes on a later frame: the folder is the one that was asked for, and
    ///  the file is shown when that folder still is
    private void Import(string file, string into_root, string into)
    {
      string name = System.IO.Path.GetFileName(file);
      string to = System.IO.Path.Combine(into_root, into, name);
      if (System.IO.File.Exists(to) || System.IO.Directory.Exists(to))
      {
        Say($"There is a '{name}' here already.");
        return;
      }
      try
      {
        System.IO.File.Copy(file, to);
      }
      catch (Exception e)
      {
        Say($"'{name}' could not be copied in: {e.Message}");
        return;
      }
      /// the database has it before the folder is next drawn
      Assets.Refresh();
      if (root >= 0 && root < roots.Count && roots[root].Folder == into_root && folder == into)
      {
        select_path = folder.Length == 0 ? name : folder + "/" + name;
      }
    }

    /// the creators whose menu begins with prefix: an item for each that has no '/' after
    ///  it, and a menu for each name before a further '/', where the first of it is
    private void DrawCreators(IReadOnlyList<AssetCreator> all, string prefix)
    {
      var menus = new HashSet<string>();
      foreach (AssetCreator creator in all)
      {
        if (!creator.Menu.StartsWith(prefix, StringComparison.Ordinal))
        {
          continue;
        }
        string rest = creator.Menu.Substring(prefix.Length);
        int slash = rest.IndexOf('/');
        if (slash < 0)
        {
          if (UIWidgets.MenuItem(rest + "..."))
          {
            AskNew(creator);
          }
          continue;
        }
        string menu = rest.Substring(0, slash);
        if (menus.Add(menu) && UIWidgets.BeginMenu(menu))
        {
          DrawCreators(all, prefix + menu + "/");
          UIWidgets.EndMenu();
        }
      }
    }

    private void AskNew(AssetCreator? creator)
    {
      if (root < 0 || root >= roots.Count || !roots[root].Writable)
      {
        Say("Nothing is made here: this folder is not the project's to write.");
        return;
      }
      dialog = Dialog.New;
      dialog_opens = true;
      dialog_creator = creator;
      dialog_root = root;
      dialog_folder = folder;
      dialog_name = "";
      creator?.Opened(System.IO.Path.Combine(roots[root].Folder, folder));
    }

    /// true when the files are of a root that can be changed. says why not otherwise
    private bool CanChange(List<Asset> assets)
    {
      foreach (Asset asset in assets)
      {
        if (asset.Root < 0 || asset.Root >= roots.Count || !roots[asset.Root].Writable)
        {
          Say("The engine's own files are not changed from the editor: `edit-engine-resources` in its config file lets them be.");
          return false;
        }
      }
      return assets.Count > 0;
    }

    /// what names any of them, each once
    private static List<Asset> ReferrersOf(List<Asset> assets)
    {
      var all = new List<Asset>();
      var seen = new HashSet<ulong>();
      foreach (Asset asset in assets)
      {
        foreach (Asset referrer in Assets.ReferrersOf(asset))
        {
          if (seen.Add(referrer.Id))
          {
            all.Add(referrer);
          }
        }
      }
      return all;
    }

    private void Ask(Dialog what, List<Asset> assets)
    {
      dialog = what;
      dialog_opens = true;
      dialog_assets.Clear();
      dialog_assets.AddRange(assets);
      dialog_referrers = ReferrersOf(assets);
    }

    private void AskRename(Asset asset)
    {
      var one = new List<Asset> { asset };
      if (!CanChange(one))
      {
        return;
      }
      Ask(Dialog.Rename, one);
      dialog_name = asset.IsFolder ? asset.Name : System.IO.Path.GetFileNameWithoutExtension(asset.Name);
    }

    private void AskDelete(List<Asset> assets)
    {
      if (CanChange(assets))
      {
        Ask(Dialog.Delete, assets);
      }
    }

    /// what is dragged onto a folder is moved there. it is asked about first only when
    ///  something names what is moved
    private void AskMove(List<Asset> assets, int to_root, string to_folder)
    {
      /// what is there already, and a folder onto itself, is not a move
      assets.RemoveAll(asset => asset.Root != to_root || asset.Folder == to_folder || asset.Path == to_folder);
      if (assets.Count == 0 || !CanChange(assets))
      {
        return;
      }
      dialog_root = to_root;
      dialog_folder = to_folder;
      Ask(Dialog.Move, assets);
      if (dialog_referrers.Count == 0)
      {
        dialog = Dialog.None;
        dialog_opens = false;
        Move();
      }
    }

    private void Rename()
    {
      Asset asset = dialog_assets[0];
      string name = dialog_name.Trim();
      /// a file keeps its ending, which is its kind: only the name before it is typed
      string ending = asset.IsFolder ? "" : System.IO.Path.GetExtension(asset.Name);
      if (ending.Length > 0 && !name.EndsWith(ending, StringComparison.OrdinalIgnoreCase))
      {
        name += ending;
      }
      if (Say(Assets.Rename(asset, name)))
      {
        select_path = asset.Folder.Length == 0 ? name : asset.Folder + "/" + name;
      }
    }

    private void Delete()
    {
      foreach (Asset asset in dialog_assets)
      {
        /// a file inside a folder that went with it is gone already
        if (Assets.Get(asset.Id) != null)
        {
          Say(Assets.Remove(asset));
        }
      }
      selected.Clear();
      details_stale = true;
    }

    private void Move()
    {
      foreach (Asset asset in dialog_assets)
      {
        Say(Assets.Move(asset, dialog_folder));
      }
      selected.Clear();
      details_stale = true;
    }

    private void MakeFolder()
    {
      string name = dialog_name.Trim();
      if (Say(Assets.MakeFolder(dialog_root, dialog_folder, name)) && dialog_root == root && dialog_folder == folder)
      {
        select_path = folder.Length == 0 ? name : folder + "/" + name;
      }
    }

    /// what the question was about, made in the folder it was asked for
    private void MakeNew()
    {
      if (dialog_creator == null)
      {
        MakeFolder();
        return;
      }
      string name = dialog_name.Trim();
      if (!Say(dialog_creator.Make(System.IO.Path.Combine(roots[dialog_root].Folder, dialog_folder), name, out string made)))
      {
        return;
      }
      /// the database has it before the folder is next drawn
      Assets.Refresh();
      if (dialog_root == root && dialog_folder == folder)
      {
        select_path = folder.Length == 0 ? made : folder + "/" + made;
      }
    }

    /// a prefab of an object of the scene, in the folder that is shown. the object is an
    ///  instance of it from then on
    private void MakePrefab(SceneObject item)
    {
      if (root < 0 || root >= roots.Count || !roots[root].Writable)
      {
        Say("A prefab cannot be written here: this folder is not the project's to write.");
        return;
      }
      if (!Say(Prefabs.Make(item, System.IO.Path.Combine(roots[root].Folder, folder), out string file)))
      {
        return;
      }
      /// the database has it before the folder is next drawn
      Assets.Refresh();
      string name = System.IO.Path.GetFileName(file);
      select_path = folder.Length == 0 ? name : folder + "/" + name;
    }

    /// the one question that is open, over the window until it is answered
    private void DrawDialogs()
    {
      if (dialog == Dialog.None)
      {
        return;
      }
      
      /// the code that would make it went with its assembly while the question was open
      if (dialog == Dialog.New && dialog_creator != null && !dialog_creator.Registered)
      {
        dialog = Dialog.None;
        dialog_creator = null;
        dialog_opens = false;
        return;
      }

      string title = dialog switch
      {
        Dialog.Rename => "Rename",
        Dialog.Delete => "Delete",
        Dialog.Move => "Move",
        _ => "New " + (dialog_creator?.Label ?? "Folder"),
      } + "###asset-dialog";

      if (dialog_opens)
      {
        UIWidgets.OpenPopup(title);
      }

      if (!UIWidgets.BeginPopupModal(title, (int)WindowFlags.AlwaysAutoResize))
      {
        /// it was closed without an answer
        dialog = Dialog.None;
        dialog_creator = null;
        dialog_opens = false;
        return;
      }

      bool done = false;
      bool cancelled = UIWidgets.IsKeyPressed(Key.Escape, false);
      switch (dialog)
      {
        case Dialog.Rename:
        {
          Asset asset = dialog_assets[0];
          UIWidgets.Text($"A new name for '{asset.Name}'");
          bool entered = DrawNameField();
          if (!asset.IsFolder)
          {
            UIWidgets.TextDisabled($"It keeps its ending, '{System.IO.Path.GetExtension(asset.Name)}'.");
          }
          DrawReferrers("Once it has another name they no longer find it.");
          UIWidgets.BeginDisabled(dialog_name.Trim().Length == 0);
          if (UIWidgets.Button("Rename###asset-dialog-yes") || (entered && dialog_name.Trim().Length > 0))
          {
            Rename();
            done = true;
          }
          UIWidgets.EndDisabled();
          break;
        }

        case Dialog.Delete:
        {
          UIWidgets.Text(dialog_assets.Count == 1 ? $"Take '{dialog_assets[0].Name}' to the system's bin?" : $"Take these {dialog_assets.Count} to the system's bin?");
          DrawNames(dialog_assets, dialog_assets.Count > 1);
          foreach (Asset asset in dialog_assets)
          {
            if (asset.IsFolder)
            {
              UIWidgets.TextDisabled("A folder goes with everything in it.");
              break;
            }
          }
          DrawReferrers("Once it is gone they no longer find it.");
          if (UIWidgets.Button("Delete###asset-dialog-yes"))
          {
            Delete();
            done = true;
          }
          break;
        }

        case Dialog.Move:
        {
          string to = dialog_folder.Length == 0 ? roots[dialog_root].Name : dialog_folder;
          UIWidgets.Text(dialog_assets.Count == 1 ? $"Move '{dialog_assets[0].Name}' into '{to}'?" : $"Move these {dialog_assets.Count} into '{to}'?");
          DrawNames(dialog_assets, dialog_assets.Count > 1);
          DrawReferrers("Once it is moved they no longer find it.");
          if (UIWidgets.Button("Move###asset-dialog-yes"))
          {
            Move();
            done = true;
          }
          break;
        }

        default:
        {
          string where = dialog_folder.Length == 0 ? roots[dialog_root].Name : dialog_folder;
          string what = dialog_creator?.Label ?? "Folder";
          UIWidgets.Text($"A new {what.ToLowerInvariant()} in '{where}'");
          bool entered = DrawNameField();
          if (dialog_creator != null && dialog_creator.Ending.Length > 0)
          {
            UIWidgets.TextDisabled($"Its file is named for it, and ends in '{dialog_creator.Ending}'.");
          }
          /// what it asks besides a name
          bool ready = dialog_creator == null || dialog_creator.Draw();
          bool named = dialog_name.Trim().Length > 0;
          UIWidgets.BeginDisabled(!named || !ready);
          if (UIWidgets.Button("Make###asset-dialog-yes") || (entered && named && ready))
          {
            MakeNew();
            done = true;
          }
          UIWidgets.EndDisabled();
          break;
        }
      }
      UIWidgets.SameLine();
      if (UIWidgets.Button("Cancel###asset-dialog-no") || cancelled)
      {
        done = true;
      }

      dialog_opens = false;
      if (done)
      {
        dialog = Dialog.None;
        dialog_creator = null;
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndPopup();
    }

    /// the field a name is typed in. true when Enter ended the typing
    private bool DrawNameField()
    {
      if (dialog_opens)
      {
        UIWidgets.SetKeyboardFocusHere();
      }
      UIWidgets.SetNextItemWidth(320f);
      UIWidgets.InputText("###asset-dialog-name", ref dialog_name, 128);
      return UIWidgets.IsItemDeactivatedAfterEdit() && UIWidgets.IsKeyPressed(Key.Enter, false);
    }

    private static void DrawNames(List<Asset> assets, bool shown)
    {
      if (!shown)
      {
        return;
      }
      for (int i = 0; i < assets.Count && i < kNamesListed; i++)
      {
        UIWidgets.TextDisabled("  " + assets[i].Path);
      }
      if (assets.Count > kNamesListed)
      {
        UIWidgets.TextDisabled($"  and {assets.Count - kNamesListed} more");
      }
    }

    /// what names the files the question is about, and what becomes of that
    private void DrawReferrers(string consequence)
    {
      if (dialog_referrers.Count == 0)
      {
        return;
      }
      UIWidgets.Spacing();
      UIWidgets.TextColored(kProblem, dialog_referrers.Count == 1 ? "One file names it, and is not written again:" : $"{dialog_referrers.Count} files name it, and are not written again:");
      DrawNames(dialog_referrers, true);
      UIWidgets.TextDisabled(consequence);
      UIWidgets.Spacing();
    }
  }
}
