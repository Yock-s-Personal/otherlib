using System;
using System.Collections.Generic;
using System.Reflection;
using OtherCsBindings;

namespace Other.Editor
{
  /// something made in a folder that asks more than a name: it has rows of its own under
  ///  the name field, and makes what it makes itself
  public abstract class AssetCreateDialog
  {
    /// what its item is called where new things are made: "Material". a '/' puts it in a
    ///  menu under that one: "Data/Loot Table"
    public abstract string Menu { get; }
    /// what the name of the file ends in: ".oass". empty for what is not one file of a kind
    public virtual string Ending => "";
    /// the lower is the higher in the menu
    public virtual int Order => 0;

    /// the question is asked, for that folder: what its rows show begins here
    public virtual void Opened(string folder)
    {
    }

    /// draws its rows, each frame the question is open. false while what they say cannot
    ///  be made, which greys the button
    public virtual bool Draw()
    {
      return true;
    }

    /// makes it in that folder, under the name that was typed. nothing when it was made,
    ///  and otherwise why it was not
    public abstract string Make(string folder, string name);
  }

  /// one thing that can be made in a folder. disposed, it no longer can
  public sealed class AssetCreator : IDisposable
  {
    public string Menu { get; }
    /// the last part of Menu, which is what a question about it calls it
    public string Label { get; }
    public string Ending { get; }
    public int Order { get; }
    /// false once it is disposed, or the assembly its code was written in is gone
    public bool Registered { get; internal set; } = true;

    internal readonly Func<string, string>? make;
    internal readonly AssetCreateDialog? dialog;
    internal readonly Assembly owner;

    internal AssetCreator(string menu, string ending, int order, Func<string, string>? make, AssetCreateDialog? dialog, Assembly owner)
    {
      Menu = menu;
      Label = menu.Substring(menu.LastIndexOf('/') + 1);
      Ending = ending;
      Order = order;
      this.make = make;
      this.dialog = dialog;
      this.owner = owner;
    }

    public void Dispose()
    {
      AssetCreators.Remove(this);
    }

    /// its question was opened for that folder
    public void Opened(string folder)
    {
      try
      {
        dialog?.Opened(folder);
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"Opening the question for a new '{Menu}' threw: {e}");
      }
    }

    /// the rows it has under the name field. false while what they say cannot be made
    public bool Draw()
    {
      try
      {
        return dialog == null || dialog.Draw();
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"Drawing the question for a new '{Menu}' threw: {e}");
        return false;
      }
    }

    /// makes it in a folder under a name. nothing when it was made, and otherwise why it
    ///  was not. made is the name of the file it would be found by, in that folder
    public string Make(string folder, string name, out string made)
    {
      made = name + Ending;
      try
      {
        return dialog != null ? dialog.Make(folder, name) : make!(System.IO.Path.Combine(folder, made));
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"Making a new '{Menu}' named '{name}' threw: {e}");
        return "It could not be made: see the log.";
      }
    }
  }

  /// what can be made in a folder of the project: each is an item where new things are
  ///  made in the Asset Browser, and a question that asks its name. a menu has one of a
  ///  name; the one registered last is it, so a project's own takes the place of the
  ///  editor's until its code goes
  public static class AssetCreators
  {
    private static readonly List<AssetCreator> registered = new();
    /// what All gives: in order, and one of a name. null when it is to be made again
    private static List<AssetCreator>? listed;
    private static bool watching_unloads;

    /// make is given the whole file to write, which is the folder, the name that was
    ///  typed and the ending. it answers with nothing when the file was written, and
    ///  otherwise with why it was not
    public static AssetCreator Register(string menu, string ending, Func<string, string> make, int order = 0)
    {
      return Add(new AssetCreator(menu, ending, order, make, null, make.Method.DeclaringType?.Assembly ?? Assembly.GetCallingAssembly()));
    }

    public static AssetCreator Register(AssetCreateDialog dialog)
    {
      return Add(new AssetCreator(dialog.Menu, dialog.Ending, dialog.Order, null, dialog, dialog.GetType().Assembly));
    }

    /// in the order a menu shows them: by Order, and those of one Order as they were
    ///  registered
    public static IReadOnlyList<AssetCreator> All
    {
      get
      {
        if (listed == null)
        {
          listed = new List<AssetCreator>();
          for (int i = 0; i < registered.Count; i++)
          {
            /// one registered later under the same name is the one of that name
            bool replaced = false;
            for (int later = i + 1; later < registered.Count && !replaced; later++)
            {
              replaced = registered[later].Menu == registered[i].Menu;
            }
            if (!replaced)
            {
              listed.Add(registered[i]);
            }
          }
          /// a sort that keeps the order of those that are equal
          for (int i = 1; i < listed.Count; i++)
          {
            AssetCreator moved = listed[i];
            int at = i;
            for (; at > 0 && listed[at - 1].Order > moved.Order; at--)
            {
              listed[at] = listed[at - 1];
            }
            listed[at] = moved;
          }
        }
        return listed;
      }
    }

    private static AssetCreator Add(AssetCreator creator)
    {
      if (!watching_unloads)
      {
        watching_unloads = true;
        ScriptAssemblies.Unloading += Forget;
      }
      registered.Add(creator);
      listed = null;
      return creator;
    }

    internal static void Remove(AssetCreator creator)
    {
      creator.Registered = false;
      registered.Remove(creator);
      listed = null;
    }

    /// a creator is code of the assembly it was written in: when that goes, so does it
    private static void Forget(Assembly assembly)
    {
      bool all = assembly == typeof(AssetCreators).Assembly;
      for (int i = registered.Count - 1; i >= 0; i--)
      {
        if (all || registered[i].owner == assembly)
        {
          registered[i].Registered = false;
          registered.RemoveAt(i);
        }
      }
      listed = null;
      if (all)
      {
        ScriptAssemblies.Unloading -= Forget;
        watching_unloads = false;
      }
    }
  }
}
