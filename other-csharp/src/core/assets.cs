using System.Collections.Generic;
using OtherCsBindings;

namespace Other
{
  /// what a file is to the engine, by its ending, and for a file of declarations by what it
  ///  declares
  /// \note the engine's asset::type is the same list in the same order
  public enum AssetKind
  {
    Texture = 0,
    Model,
    Animation,
    ScriptProject,
    ScriptAssembly,
    ScriptFile,
    Script,
    Audio,
    Scene,
    InputMap,
    RenderPipeline,
    Declaration,
    Material,
    Font,
    /// one object and what is under it, to be laid down in a scene any number of times
    Prefab,
    /// the states an object's animation can be in, and what moves it between them
    AnimationGraph,
    /// what the editor writes a surface shader's text from. nothing loads one
    SurfaceGraph,
    /// a folder, or a file of no kind the engine knows
    Other,
  }

  /// how far the engine is with a file as an asset of its own
  /// \note the engine's asset_state is the same list in the same order
  public enum AssetLoadState
  {
    /// the engine has not been asked for it
    NotAnAsset = -1,
    Loading = 0,
    Loaded,
    OutOfDate,
    RefreshingUnload,
    RefreshingLoad,
    Unloading,
    Unloaded,
    Failed,
  }

  /// what a list has in it besides the files of a kind the engine knows that are in one
  ///  folder
  [System.Flags]
  public enum AssetListing : uint
  {
    None = 0,
    /// everything below the folder, and not only what is in it
    Recursive = 1,
    Folders = 2,
    /// files of no kind the engine knows
    OtherFiles = 4,
    /// the folders alone
    NoFiles = 8,
  }

  /// a folder whose files the database has
  public sealed class AssetRoot
  {
    public int Index { get; internal set; }
    /// what its files are written under: "test-project", "engine"
    public string Name { get; internal set; } = "";
    /// where it is on the disk
    public string Folder { get; internal set; } = "";
    /// under a root that is not writable nothing is made, renamed, moved or deleted
    public bool Writable { get; internal set; }
  }

  /// a file or a folder the database has
  public sealed class Asset
  {
    /// the same on every machine, and another once the file is renamed or moved
    public ulong Id { get; internal set; }
    public int Root { get; internal set; }
    public bool IsFolder { get; internal set; }
    public AssetKind Kind { get; internal set; }
    /// under its root, with forward slashes: "assets/materials/gold.oass"
    public string Path { get; internal set; } = "";
    public ulong Size { get; internal set; }
    /// when it was last written, as the file system counts it: only to tell a change by
    public long Modified { get; internal set; }

    /// its last part: "gold.oass"
    public string Name
    {
      get
      {
        int slash = Path.LastIndexOf('/');
        return slash < 0 ? Path : Path.Substring(slash + 1);
      }
    }

    /// the folder it is in, under its root. empty at the top
    public string Folder
    {
      get
      {
        int slash = Path.LastIndexOf('/');
        return slash < 0 ? "" : Path.Substring(0, slash);
      }
    }

    /// as a scene writes it: "test-project://assets/materials/gold.oass"
    public string Written => Assets.WrittenOf(Id);
    /// where it is on the disk
    public string File => Assets.FileOf(Id);
  }

  /// the files the open project has, and the engine's own, by folder and by kind. it is
  ///  kept by the engine as the disk changes, when the driver asks for it: an editor does,
  ///  and a game does not, where every list is empty and nothing can be changed. a change
  ///  answers with nothing when it was made, and otherwise with why it was not
  public static unsafe class Assets
  {
    [NativeFunction("AssetsAvailable")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeAvailable;
    [NativeFunction("AssetsRevision")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativeRevision;
    [NativeFunction("AssetsRootCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeRootCount;
    [NativeFunction("AssetsRootAt")]
    internal static delegate* unmanaged[Cdecl]<int, NativeBool32*, byte*> NativeRootAt;
    [NativeFunction("AssetsRootFolder")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeRootFolder;
    [NativeFunction("AssetsList")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, byte*, uint, uint, int> NativeList;
    [NativeFunction("AssetsReferrers")]
    internal static delegate* unmanaged[Cdecl]<ulong, int> NativeReferrers;
    [NativeFunction("AssetsReferrersWhenRead")]
    internal static delegate* unmanaged[Cdecl]<ulong, int> NativeReferrersWhenRead;
    [NativeFunction("AssetsListed")]
    internal static delegate* unmanaged[Cdecl]<int, ulong*, int*, int*, NativeBool32*, ulong*, long*, byte*> NativeListed;
    [NativeFunction("AssetsFind")]
    internal static delegate* unmanaged[Cdecl]<byte*, ulong> NativeFind;
    [NativeFunction("AssetsGet")]
    internal static delegate* unmanaged[Cdecl]<ulong, int*, int*, NativeBool32*, ulong*, long*, NativeBool32> NativeGet;
    [NativeFunction("AssetsPath")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativePath;
    [NativeFunction("AssetsWritten")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativeWritten;
    [NativeFunction("AssetsFile")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativeFile;
    [NativeFunction("AssetsLoadState")]
    internal static delegate* unmanaged[Cdecl]<ulong, int> NativeLoadState;
    [NativeFunction("AssetsMakeFolder")]
    internal static delegate* unmanaged[Cdecl]<int, byte*, byte*, byte*> NativeMakeFolder;
    [NativeFunction("AssetsRename")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*> NativeRename;
    [NativeFunction("AssetsMove")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*, byte*> NativeMove;
    [NativeFunction("AssetsRemove")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativeRemove;
    [NativeFunction("AssetsRefresh")]
    internal static delegate* unmanaged[Cdecl]<void> NativeRefresh;
    [NativeFunction("AssetsKindName")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeKindName;
    [NativeFunction("AssetsReadFile")]
    internal static delegate* unmanaged[Cdecl]<byte*, int> NativeReadFile;
    [NativeFunction("AssetsTakeFile")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, void> NativeTakeFile;
    [NativeFunction("AssetsWriteFile")]
    internal static delegate* unmanaged[Cdecl]<byte*, byte*, int, byte*> NativeWriteFile;

    /// what a list asks for besides its folder
    private const uint kRecursive = 1;
    private const uint kFolders = 2;
    private const uint kOtherFiles = 4;
    private const uint kNoFiles = 8;

    /// the driver keeps a database
    public static bool Available => NativeAvailable();

    /// goes up whenever a file or folder is added, removed or changed. what was listed
    ///  is good until it moves
    public static ulong Revision => NativeRevision();

    public static List<AssetRoot> Roots()
    {
      var roots = new List<AssetRoot>();
      int count = NativeRootCount();
      for (int i = 0; i < count; i++)
      {
        NativeBool32 writable = false;
        string name = Utf8Arg.Read(NativeRootAt(i, &writable));
        roots.Add(new AssetRoot { Index = i, Name = name, Folder = Utf8Arg.Read(NativeRootFolder(i)), Writable = writable });
      }
      return roots;
    }

    /// what is in one folder of a root: its folders, and its files of a kind the engine
    ///  knows, in the order of their names. the top of the root for an empty folder
    public static List<Asset> In(int root, string folder = "", bool other_files = false)
    {
      return List(root, folder, "", 0, kFolders | (other_files ? kOtherFiles : 0));
    }

    /// the files below a folder, or of every root for -1, whose names have that text in
    ///  them, in any case, and whose kind is one of those given; of any kind for none
    public static List<Asset> Find(string text, int root = -1, string under = "", params AssetKind[] kinds)
    {
      uint mask = 0;
      foreach (AssetKind kind in kinds)
      {
        mask |= 1u << (int)kind;
      }
      return List(root, under, text, mask, kRecursive);
    }

    /// every folder below a folder of a root, in the order of their paths
    public static List<Asset> Folders(int root, string under = "")
    {
      return List(root, under, "", 0, kRecursive | kFolders | kNoFiles);
    }

    /// what a root has in or below a folder, as asked: with that text in its name, in any
    ///  case, and for a file of a kind that is one of those given; of any kind for none
    public static List<Asset> Query(int root, string under, string text, AssetListing listing, params AssetKind[] kinds)
    {
      uint mask = 0;
      foreach (AssetKind kind in kinds)
      {
        mask |= 1u << (int)kind;
      }
      return List(root, under, text, mask, (uint)listing);
    }

    /// every file of one kind, in every root
    public static List<Asset> OfKind(AssetKind kind)
    {
      return List(-1, "", "", 1u << (int)kind, kRecursive);
    }

    private static List<Asset> List(int root, string under, string text, uint kinds, uint flags)
    {
      using var under_utf8 = new Utf8Arg(under, stackalloc byte[Utf8Arg.StackSize]);
      using var text_utf8 = new Utf8Arg(text, stackalloc byte[Utf8Arg.StackSize]);
      return Listed(NativeList(root, under_utf8.Pointer, text_utf8.Pointer, kinds, flags));
    }

    private static List<Asset> Listed(int count)
    {
      var assets = new List<Asset>(count);
      for (int i = 0; i < count; i++)
      {
        ulong id = 0;
        int root = 0;
        int kind = 0;
        NativeBool32 folder = false;
        ulong size = 0;
        long modified = 0;
        string path = Utf8Arg.Read(NativeListed(i, &id, &root, &kind, &folder, &size, &modified));
        if (id != 0)
        {
          assets.Add(new Asset { Id = id, Root = root, Kind = KindOf(kind), IsFolder = folder, Path = path, Size = size, Modified = modified });
        }
      }
      return assets;
    }

    private static AssetKind KindOf(int kind)
    {
      return kind >= 0 && kind <= (int)AssetKind.Other ? (AssetKind)kind : AssetKind.Other;
    }

    /// by what a scene writes ("test-project://assets/materials/gold.oass") or by where
    ///  the file is. null when the database has no such file
    public static Asset? Get(string written)
    {
      using var written_utf8 = new Utf8Arg(written, stackalloc byte[Utf8Arg.StackSize]);
      return Get(NativeFind(written_utf8.Pointer));
    }

    public static Asset? Get(ulong id)
    {
      int root = 0;
      int kind = 0;
      NativeBool32 folder = false;
      ulong size = 0;
      long modified = 0;
      if (id == 0 || !NativeGet(id, &root, &kind, &folder, &size, &modified))
      {
        return null;
      }
      return new Asset { Id = id, Root = root, Kind = KindOf(kind), IsFolder = folder, Path = Utf8Arg.Read(NativePath(id)), Size = size, Modified = modified };
    }

    internal static string WrittenOf(ulong id) => Utf8Arg.Read(NativeWritten(id));
    internal static string FileOf(ulong id) => Utf8Arg.Read(NativeFile(id));

    /// how far the engine is with the file as an asset of its own
    public static AssetLoadState LoadStateOf(Asset asset)
    {
      int state = NativeLoadState(asset.Id);
      return state >= 0 && state <= (int)AssetLoadState.Failed ? (AssetLoadState)state : AssetLoadState.NotAnAsset;
    }

    /// the scenes and materials that name it; for a folder, that name anything in it.
    ///  what renaming, moving or deleting it would leave pointing at nothing
    ///  it reads every scene and material that was written since it was last read, which
    ///  for a project just opened is all of them: for an answer that has to be whole
    public static List<Asset> ReferrersOf(Asset asset)
    {
      return Listed(NativeReferrers(asset.Id));
    }

    /// the same for what asks every frame: nothing is read for it. false while the
    ///  project's scenes and materials are still being read, which the engine does one a
    ///  frame from the first time anything asks
    public static bool TryReferrersOf(Asset asset, out List<Asset> referrers)
    {
      int count = NativeReferrersWhenRead(asset.Id);
      referrers = count >= 0 ? Listed(count) : new List<Asset>();
      return count >= 0;
    }

    public static string MakeFolder(int root, string parent, string name)
    {
      using var parent_utf8 = new Utf8Arg(parent, stackalloc byte[Utf8Arg.StackSize]);
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeMakeFolder(root, parent_utf8.Pointer, name_utf8.Pointer));
    }

    /// a file keeps its ending. nothing that names it is written again: ReferrersOf says
    ///  what does
    public static string Rename(Asset asset, string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeRename(asset.Id, name_utf8.Pointer));
    }

    /// into another folder of its own root
    public static string Move(Asset asset, string folder)
    {
      using var folder_utf8 = new Utf8Arg(folder, stackalloc byte[Utf8Arg.StackSize]);
      return Utf8Arg.Read(NativeMove(asset.Id, folder_utf8.Pointer));
    }

    /// to the system's bin, from which it can be had back
    public static string Remove(Asset asset)
    {
      return Utf8Arg.Read(NativeRemove(asset.Id));
    }

    /// looks at the disk now. it is looked at about once a second without this
    public static void Refresh()
    {
      NativeRefresh();
    }

    /// what a kind is called: "Material"
    public static string KindName(AssetKind kind)
    {
      return Utf8Arg.Read(NativeKindName((int)kind));
    }

    /// a whole file of the project's or the engine's, of any kind, found as an asset's
    ///  path is: as a scene writes it ("test-project://assets/data/heights.bin"), from the
    ///  project's folder, or by where it is. null, with why in the log, when the path leads
    ///  to no file. a game has it as an editor does, and a package has the file only when
    ///  the project's [package] keep names it or a scene does
    public static byte[]? ReadBytes(string path)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      int size = NativeReadFile(path_utf8.Pointer);
      if (size < 0)
      {
        return null;
      }
      byte[] bytes = new byte[size];
      fixed (byte* into = bytes)
      {
        /// an empty one is taken too: the engine keeps what it read until it is
        NativeTakeFile(into, size);
      }
      return bytes;
    }

    /// the same file as UTF-8 text
    public static string? ReadText(string path)
    {
      byte[]? bytes = ReadBytes(path);
      return bytes == null ? null : System.Text.Encoding.UTF8.GetString(bytes);
    }

    /// writes a whole file, for a tool: at an asset path
    ///  ("test-project://assets/data/heights.bin"), a path from the project's folder, or
    ///  a whole path on the disk, as an [AssetCreateMenu] method is given one. its folders
    ///  are made, a file already there is written over, and the disk is looked at again.
    ///  empty when it was written; otherwise why it was not. what a game keeps of its own
    ///  is Storage's
    public static string WriteBytes(string path, System.ReadOnlySpan<byte> bytes)
    {
      using var path_utf8 = new Utf8Arg(path, stackalloc byte[Utf8Arg.StackSize]);
      string why;
      fixed (byte* from = bytes)
      {
        why = Utf8Arg.Read(NativeWriteFile(path_utf8.Pointer, from, bytes.Length));
      }
      if (why.Length == 0)
      {
        NativeRefresh();
      }
      return why;
    }

    /// the same with UTF-8 text
    public static string WriteText(string path, string text)
    {
      return WriteBytes(path, System.Text.Encoding.UTF8.GetBytes(text));
    }
  }
}
