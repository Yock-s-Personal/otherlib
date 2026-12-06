using System;
using System.Collections.Generic;
using System.Reflection;
using OtherCsBindings;

namespace Other.Editor
{
  /// something done to a file from its menu in the Asset Browser. disposed, it no longer is
  public sealed class AssetAction : IDisposable
  {
    public string Menu { get; }
    /// the last part of Menu
    public string Label { get; }
    /// the kind of file it is for. null for any kind
    public AssetKind? Kind { get; }
    /// what the name of a file it is for ends in. empty for any
    public string Ending { get; }
    public int Order { get; }
    /// false once it is disposed, or the assembly its code was written in is gone
    public bool Registered { get; internal set; } = true;

    internal readonly Func<Asset, string> run;
    internal readonly Assembly owner;

    internal AssetAction(string menu, AssetKind? kind, string ending, int order, Func<Asset, string> run, Assembly owner)
    {
      Menu = menu;
      Label = menu.Substring(menu.LastIndexOf('/') + 1);
      Kind = kind;
      Ending = ending;
      Order = order;
      this.run = run;
      this.owner = owner;
    }

    public void Dispose()
    {
      AssetActions.Remove(this);
    }

    /// whether it is in the menu of that file. a folder has none
    public bool IsFor(Asset asset)
    {
      return !asset.IsFolder && IsFor(asset.Kind, asset.Name);
    }

    /// whether it is in the menu of a file of that kind and name
    public bool IsFor(AssetKind kind, string name)
    {
      return (Kind == null || Kind == kind) && name.EndsWith(Ending, StringComparison.OrdinalIgnoreCase);
    }

    /// nothing when it was done, and otherwise why it was not
    public string Run(Asset asset)
    {
      try
      {
        return run(asset) ?? "";
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"'{Menu}' on '{asset.Path}' threw: {e}");
        return "It could not be done: see the log.";
      }
    }
  }

  /// what can be done to a file of the project from its menu in the Asset Browser, besides
  ///  what the browser does to every file. an action is for the files of one kind, for
  ///  those whose names end one way, or for every file. a file has one of a name; the one
  ///  registered last is it. there are two ways in: Register, and a declaration
  ///  ([AssetActionMenu], read from every script assembly that is loaded)
  public static class AssetActions
  {
    private static readonly List<AssetAction> registered = new();
    /// the assemblies whose declarations have not been read yet
    private static readonly List<Assembly> unread = new();
    private static bool watching;

    /// for the files of one kind. run answers with nothing when it was done, and otherwise
    ///  with why it was not
    public static AssetAction Register(AssetKind kind, string menu, Func<Asset, string> run, int order = 0)
    {
      return Add(new AssetAction(menu, kind, "", order, run, run.Method.DeclaringType?.Assembly ?? Assembly.GetCallingAssembly()));
    }

    /// for the files whose names end that way (".toml"), of whatever kind. every file when
    ///  ending is empty
    public static AssetAction Register(string ending, string menu, Func<Asset, string> run, int order = 0)
    {
      return Add(new AssetAction(menu, null, ending, order, run, run.Method.DeclaringType?.Assembly ?? Assembly.GetCallingAssembly()));
    }

    /// those in the menu of that file, in the order it shows them: by Order, and those of
    ///  one Order as they were registered
    public static List<AssetAction> For(Asset asset)
    {
      return asset.IsFolder ? new List<AssetAction>() : For(asset.Kind, asset.Name);
    }

    /// those in the menu of a file of that kind and name
    public static List<AssetAction> For(AssetKind kind, string name)
    {
      Watch();
      try
      {
        ReadAssemblies();
      }
      catch (Exception e)
      {
        Core.Logger.LogError($"What the loaded assemblies declare can be done to a file could not be read: {e}");
        unread.Clear();
      }

      var found = new List<AssetAction>();
      for (int i = 0; i < registered.Count; i++)
      {
        if (!registered[i].IsFor(kind, name))
        {
          continue;
        }
        /// one registered later under the same name, for this file too, is the one
        bool replaced = false;
        for (int later = i + 1; later < registered.Count && !replaced; later++)
        {
          replaced = registered[later].Menu == registered[i].Menu && registered[later].IsFor(kind, name);
        }
        if (!replaced)
        {
          found.Add(registered[i]);
        }
      }
      /// a sort that keeps the order of those that are equal
      for (int i = 1; i < found.Count; i++)
      {
        AssetAction moved = found[i];
        int at = i;
        for (; at > 0 && found[at - 1].Order > moved.Order; at--)
        {
          found[at] = found[at - 1];
        }
        found[at] = moved;
      }
      return found;
    }

    private static void Watch()
    {
      if (watching)
      {
        return;
      }
      watching = true;
      ScriptAssemblies.Loaded += AssemblyLoaded;
      ScriptAssemblies.Unloading += Forget;
      unread.AddRange(ScriptAssemblies.All);
    }

    private static void AssemblyLoaded(Assembly assembly)
    {
      if (!unread.Contains(assembly))
      {
        unread.Add(assembly);
      }
    }

    /// read when a file's actions are next asked for, not when the assembly is loaded: its
    ///  native functions are not bound yet then
    private static void ReadAssemblies()
    {
      for (int i = 0; i < unread.Count; i++)
      {
        Read(unread[i]);
      }
      unread.Clear();
    }

    private static void Read(Assembly assembly)
    {
      /// only an assembly written against the one the declaration is in can have one
      Assembly declares = typeof(AssetActionMenuAttribute).Assembly;
      string api = declares.GetName().Name!;
      if (assembly != declares && !Array.Exists(assembly.GetReferencedAssemblies(), name => name.Name == api))
      {
        return;
      }

      Type[] types;
      try
      {
        types = assembly.GetTypes();
      }
      catch (ReflectionTypeLoadException e)
      {
        Core.Logger.LogError($"Some types of '{assembly.GetName().Name}' could not be loaded, so what it declares can be done to a file may be missing: {e.Message}");
        types = Array.FindAll(e.Types, type => type != null)!;
      }

      const BindingFlags kOwn = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly;
      foreach (Type type in types)
      {
        foreach (MethodInfo method in type.GetMethods(kOwn))
        {
          try
          {
            Read(method, assembly);
          }
          catch (Exception e)
          {
            Core.Logger.LogError($"What '{type.FullName}.{method.Name}' declares can be done to a file could not be read: {e.Message}");
          }
        }
      }
    }

    private static void Read(MethodInfo method, Assembly assembly)
    {
      var declared = method.GetCustomAttribute<AssetActionMenuAttribute>(false);
      if (declared == null)
      {
        return;
      }
      string where = $"{method.DeclaringType?.FullName}.{method.Name}";
      ParameterInfo[] given = method.GetParameters();
      if (!method.IsStatic || method.ContainsGenericParameters || method.ReturnType != typeof(string) || given.Length != 1 || given[0].ParameterType != typeof(Asset))
      {
        Core.Logger.LogError($"'{where}' is declared to be '{declared.Menu}' in the menu of a file but is not a static method that is given the file and answers with why it was not done: static string {method.Name}(Asset asset).");
        return;
      }
      if (declared.Menu.Length == 0 || declared.Menu.EndsWith('/'))
      {
        Core.Logger.LogError($"'{where}' is declared to be in the menu of a file under no name.");
        return;
      }
      Add(new AssetAction(declared.Menu, declared.HasKind ? declared.Kind : null, declared.Ending, declared.Order, method.CreateDelegate<Func<Asset, string>>(), assembly));
    }

    private static AssetAction Add(AssetAction action)
    {
      Watch();
      registered.Add(action);
      return action;
    }

    internal static void Remove(AssetAction action)
    {
      action.Registered = false;
      registered.Remove(action);
    }

    /// an action is code of the assembly it was written in: when that goes, so does it
    private static void Forget(Assembly assembly)
    {
      unread.Remove(assembly);
      bool all = assembly == typeof(AssetActions).Assembly;
      for (int i = registered.Count - 1; i >= 0; i--)
      {
        if (all || registered[i].owner == assembly)
        {
          registered[i].Registered = false;
          registered.RemoveAt(i);
        }
      }
      if (all)
      {
        ScriptAssemblies.Loaded -= AssemblyLoaded;
        ScriptAssemblies.Unloading -= Forget;
        unread.Clear();
        watching = false;
      }
    }
  }
}
