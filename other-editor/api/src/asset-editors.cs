using System;
using System.Collections.Generic;
using System.Reflection;
using OtherCsBindings;

namespace Other.Editor
{
  /// what opens one kind of asset. disposed, it no longer does
  public sealed class AssetEditor : IDisposable
  {
    public AssetKind Kind { get; }
    /// the ending of the files it opens (".surface"), for files of no kind the engine
    ///  knows. empty for the editor of a kind
    public string Ending { get; }
    /// what a menu calls opening with it: "Open in the Material Editor"
    public string Label { get; }

    internal readonly Func<Asset, string> open;
    internal readonly Assembly owner;

    internal AssetEditor(AssetKind kind, string ending, string label, Func<Asset, string> open, Assembly owner)
    {
      Kind = kind;
      Ending = ending;
      Label = label;
      this.open = open;
      this.owner = owner;
    }

    public void Dispose()
    {
      AssetEditors.Remove(this);
    }
  }

  /// the editor of each kind of asset: what a double click on a file opens. a kind has one;
  ///  the one registered last is it, so a project's own editor for a kind takes the place
  ///  of the editor's until its code goes
  public static class AssetEditors
  {
    private static readonly List<AssetEditor> editors = new();
    private static bool watching_unloads;

    /// open answers with nothing when the asset was opened, and otherwise with why it
    ///  was not
    public static AssetEditor Register(AssetKind kind, string label, Func<Asset, string> open)
    {
      return Register(kind, "", label, open, open.Method.DeclaringType?.Assembly ?? Assembly.GetCallingAssembly());
    }

    /// for files of no kind the engine knows, by their ending with its dot (".surface")
    public static AssetEditor Register(string ending, string label, Func<Asset, string> open)
    {
      return Register(AssetKind.Other, ending.ToLowerInvariant(), label, open, open.Method.DeclaringType?.Assembly ?? Assembly.GetCallingAssembly());
    }

    private static AssetEditor Register(AssetKind kind, string ending, string label, Func<Asset, string> open, Assembly owner)
    {
      if (!watching_unloads)
      {
        watching_unloads = true;
        ScriptAssemblies.Unloading += Forget;
      }
      var editor = new AssetEditor(kind, ending, label, open, owner);
      editors.Add(editor);
      return editor;
    }

    internal static void Remove(AssetEditor editor)
    {
      editors.Remove(editor);
    }

    /// null for a kind nothing opens
    public static AssetEditor? For(AssetKind kind)
    {
      for (int i = editors.Count - 1; i >= 0; i--)
      {
        if (editors[i].Kind == kind && editors[i].Ending.Length == 0)
        {
          return editors[i];
        }
      }
      return null;
    }

    /// what opens that file: its kind's editor, and for a file of no kind its ending's
    public static AssetEditor? For(Asset asset)
    {
      if (asset.IsFolder)
      {
        return null;
      }
      if (asset.Kind != AssetKind.Other)
      {
        return For(asset.Kind);
      }
      string ending = System.IO.Path.GetExtension(asset.Path).ToLowerInvariant();
      for (int i = editors.Count - 1; i >= 0; i--)
      {
        if (editors[i].Ending.Length > 0 && editors[i].Ending == ending)
        {
          return editors[i];
        }
      }
      return null;
    }

    /// nothing when it was opened, and otherwise why it was not
    public static string Open(Asset asset)
    {
      if (asset.IsFolder)
      {
        return "A folder is not opened in an editor.";
      }
      AssetEditor? editor = For(asset);
      if (editor == null)
      {
        return $"Nothing in the editor opens a {Assets.KindName(asset.Kind).ToLowerInvariant()} yet.";
      }

      try
      {
        return editor.open(asset);
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"Opening '{asset.Path}' threw: {e}");
        return "It could not be opened: see the log.";
      }
    }

    /// an editor is code of the assembly it was written in: when that goes, so does it
    private static void Forget(Assembly assembly)
    {
      bool all = assembly == typeof(AssetEditors).Assembly;
      editors.RemoveAll(editor => all || editor.owner == assembly);
      if (all)
      {
        ScriptAssemblies.Unloading -= Forget;
        watching_unloads = false;
      }
    }
  }
}
