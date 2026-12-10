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
    private AssetCreateMenuAttribute? declared;
    private bool declared_read;

    /// what its class was declared with, when it was: [AssetCreateMenu("Data/Loot Table")].
    ///  a class declared so is found when its assembly is loaded, and needs a constructor
    ///  that takes nothing; one that is not is handed to AssetCreators.Register
    private AssetCreateMenuAttribute? Declared
    {
      get
      {
        if (!declared_read)
        {
          declared_read = true;
          declared = GetType().GetCustomAttribute<AssetCreateMenuAttribute>(false);
        }
        return declared;
      }
    }

    /// what its item is called where new things are made: "Material". a '/' puts it in a
    ///  menu under that one: "Data/Loot Table". these three are what the class was declared
    ///  with, unless it says otherwise here
    public virtual string Menu => Declared?.Menu ?? GetType().Name;
    /// what the name of the file ends in: ".oass". empty for what is not one file of a kind
    public virtual string Ending => Declared?.Ending ?? "";
    /// the lower is the higher in the menu
    public virtual int Order => Declared?.Order ?? 0;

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

  /// the kinds whose first file the editor writes itself, for those that have no window
  ///  of their own to make them. the numbers are the editor's own
  public enum AssetTemplate
  {
    Scene = 0,
    CsBehavior,
    LuaBehavior,
    CommandScript,
    Declarations,
    InputMap,
    RenderPipeline,
    SurfaceShader,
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
    /// the number the editor knows it by when its code is not C#'s, and 0 when it is
    internal readonly ulong outside;

    internal AssetCreator(string menu, string ending, int order, Func<string, string>? make, AssetCreateDialog? dialog, Assembly owner, ulong outside = 0)
    {
      Menu = menu;
      Label = menu.Substring(menu.LastIndexOf('/') + 1);
      Ending = ending;
      Order = order;
      this.make = make;
      this.dialog = dialog;
      this.owner = owner;
      this.outside = outside;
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
  ///  editor's until its code goes. there are three ways in: Register, a declaration
  ///  ([AssetCreateMenu], read from every script assembly that is loaded), and the
  ///  editor's own list of what code that is not C#'s makes
  public static unsafe class AssetCreators
  {
    /// what code that is not C#'s can make is kept by the editor, which says with a number
    ///  when it has changed: how many there are, one of them, and one asked to make
    [NativeFunction("EditorOutsideCreators")]
    internal static delegate* unmanaged[Cdecl]<ulong*, int> NativeOutsideCount;
    [NativeFunction("EditorOutsideCreatorAt")]
    internal static delegate* unmanaged[Cdecl]<int, ulong*, int*, NativeBool32, byte*> NativeOutsideAt;
    [NativeFunction("EditorOutsideCreatorMake")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*> NativeOutsideMake;

    [NativeFunction("EditorNewAssetFile")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, byte*> NativeNewFile;

    private static readonly List<AssetCreator> registered = new();
    /// what All gives: in order, and one of a name. null when it is to be made again
    private static List<AssetCreator>? listed;
    /// the assemblies whose declarations have not been read yet
    private static readonly List<Assembly> unread = new();
    private static ulong outside_revision;
    private static bool watching;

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

    /// writes the first file of one of the engine's kinds. what the kind names by its
    ///  file (a behavior's class, a map, a pipeline) is named for it. nothing when it was
    ///  written, and otherwise why it was not: a file that is there is not written over
    public static string WriteTemplate(AssetTemplate what, string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeNewFile((int)what, file_utf8.Pointer));
    }

    /// in the order a menu shows them: by Order, and those of one Order as they were
    ///  registered
    public static IReadOnlyList<AssetCreator> All
    {
      get
      {
        Watch();
        try
        {
          ReadAssemblies();
        }
        catch (Exception e)
        {
          Core.Logger.LogError($"What the loaded assemblies declare can be made could not be read: {e}");
          unread.Clear();
        }
        ReadOutside();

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

    /// read when the list is next asked for, not when the assembly is loaded: its native
    ///  functions are not bound yet then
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
      Assembly declares = typeof(AssetCreateMenuAttribute).Assembly;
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
        Core.Logger.LogError($"Some types of '{assembly.GetName().Name}' could not be loaded, so what it declares can be made may be missing: {e.Message}");
        types = Array.FindAll(e.Types, type => type != null)!;
      }

      foreach (Type type in types)
      {
        try
        {
          Read(type, assembly);
        }
        catch (Exception e)
        {
          Core.Logger.LogError($"What '{type.FullName}' declares can be made could not be read: {e.Message}");
        }
      }
    }

    private static void Read(Type type, Assembly assembly)
    {
      var on_class = type.GetCustomAttribute<AssetCreateMenuAttribute>(false);
      if (on_class != null)
      {
        if (type.IsAbstract || !typeof(AssetCreateDialog).IsAssignableFrom(type))
        {
          Core.Logger.LogError($"'{type.FullName}' is declared to make '{on_class.Menu}' but is not a class that derives AssetCreateDialog.");
        }
        else
        {
          try
          {
            var dialog = (AssetCreateDialog)Activator.CreateInstance(type, true)!;
            Declare(new AssetCreator(dialog.Menu, dialog.Ending, dialog.Order, null, dialog, assembly), type.FullName!);
          }
          catch (Exception e)
          {
            Core.Logger.LogError($"What makes '{on_class.Menu}' could not be made from '{type.FullName}', which needs a constructor that takes nothing: {e.Message}");
          }
        }
      }

      const BindingFlags kOwn = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly;
      foreach (MethodInfo method in type.GetMethods(kOwn))
      {
        var declared = method.GetCustomAttribute<AssetCreateMenuAttribute>(false);
        if (declared == null)
        {
          continue;
        }
        string where = $"{type.FullName}.{method.Name}";
        ParameterInfo[] given = method.GetParameters();
        if (!method.IsStatic || method.ContainsGenericParameters || method.ReturnType != typeof(string) || given.Length != 1 || given[0].ParameterType != typeof(string))
        {
          Core.Logger.LogError($"'{where}' is declared to make '{declared.Menu}' but is not a static method that is given the file to write and answers with why it was not written: static string {method.Name}(string file).");
          continue;
        }
        Declare(new AssetCreator(declared.Menu, declared.Ending, declared.Order, method.CreateDelegate<Func<string, string>>(), null, assembly), where);
      }
    }

    private static void Declare(AssetCreator creator, string where)
    {
      if (creator.Label.Length == 0)
      {
        Core.Logger.LogError($"'{where}' is declared to make something that has no name.");
        return;
      }
      Add(creator);
    }

    /// read again when the editor says they have changed. one that was there before keeps
    ///  its place among the others
    private static void ReadOutside()
    {
      if (NativeOutsideCount == null)
      {
        return;
      }
      ulong revision = 0;
      int count = NativeOutsideCount(&revision);
      if (revision == outside_revision)
      {
        return;
      }
      outside_revision = revision;

      var there = new List<ulong>(count);
      for (int i = 0; i < count; i++)
      {
        ulong id = 0;
        int order = 0;
        string menu = Utf8Arg.Read(NativeOutsideAt(i, &id, &order, false));
        string ending = Utf8Arg.Read(NativeOutsideAt(i, &id, &order, true));
        ulong known_by = id;
        if (known_by == 0)
        {
          continue;
        }
        there.Add(known_by);
        if (!registered.Exists(other => other.outside == known_by))
        {
          registered.Add(new AssetCreator(menu, ending, order, file => MakeOutside(known_by, file), null, typeof(AssetCreators).Assembly, known_by));
        }
      }
      for (int i = registered.Count - 1; i >= 0; i--)
      {
        if (registered[i].outside != 0 && !there.Contains(registered[i].outside))
        {
          registered[i].Registered = false;
          registered.RemoveAt(i);
        }
      }
      listed = null;
    }

    private static string MakeOutside(ulong id, string file)
    {
      using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeOutsideMake(id, file_utf8.Pointer));
    }

    private static AssetCreator Add(AssetCreator creator)
    {
      Watch();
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
      unread.Remove(assembly);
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
        ScriptAssemblies.Loaded -= AssemblyLoaded;
        ScriptAssemblies.Unloading -= Forget;
        unread.Clear();
        outside_revision = 0;
        watching = false;
      }
    }
  }
}
