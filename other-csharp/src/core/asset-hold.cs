using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  /// an asset a script loaded and holds. it stays loaded for as long as anything holds
  ///  it, a component has it, or the project's own files reach it; what a script still
  ///  holds when a play is stopped is let go for it
  public sealed unsafe class AssetHold : IDisposable
  {
    [NativeFunction("AssetHoldLoad")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, ulong> NativeLoad;
    [NativeFunction("AssetHoldRelease")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeRelease;
    [NativeFunction("AssetHoldReload")]
    internal static delegate* unmanaged[Cdecl]<ulong, NativeBool32> NativeReload;
    [NativeFunction("AssetHoldState")]
    internal static delegate* unmanaged[Cdecl]<ulong, int> NativeState;
    [NativeFunction("AssetHoldPath")]
    internal static delegate* unmanaged[Cdecl]<ulong, byte*> NativePath;

    /// what the engine knows the asset by. 0 once it is let go
    public ulong Id { get; private set; }
    public AssetKind Kind { get; }

    private AssetHold(ulong id, AssetKind kind)
    {
      Id = id;
      Kind = kind;
    }

    /// begins loading the file a path leads to, as the kind it is said to be, and holds
    ///  it: "engine://...", a mount of the project's, or a path from the project's folder.
    ///  null, with why in the log, when the path leads nowhere or the file is of another
    ///  kind. loading takes more than a frame: ask Loaded
    public static AssetHold? Load(string path, AssetKind kind)
    {
      using var path_utf8 = new Utf8Arg(path ?? "", stackalloc byte[Utf8Arg.StackSize]);
      ulong id = NativeLoad(path_utf8.Pointer, (int)kind);
      return id != 0 ? new AssetHold(id, kind) : null;
    }

    /// how far the engine is with it. Failed once it is let go and unloaded
    public AssetLoadState State
    {
      get
      {
        int state = Id != 0 ? NativeState(Id) : (int)AssetLoadState.Failed;
        return state >= 0 && state <= (int)AssetLoadState.Failed ? (AssetLoadState)state : AssetLoadState.Failed;
      }
    }

    public bool Loaded => Id != 0 && State == AssetLoadState.Loaded;
    public bool Failed => State == AssetLoadState.Failed;

    /// done once it is loaded or has failed, and true when it is loaded. what awaits it
    ///  on the main thread goes on there. a coroutine yields the hold itself
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    public System.Threading.Tasks.Task<bool> WhenLoaded()
    {
      return Core.Timers.WhenHeld(this, System.Reflection.Assembly.GetCallingAssembly());
    }

    /// as a scene saves it. empty once it is let go and unloaded
    public string Path => Id != 0 ? Utf8Arg.Read(NativePath(Id)) : "";

    /// read again from its file, as an editor does when the file changes. it is not Loaded
    ///  until the engine is done, which WhenLoaded waits for. false, and nothing is done,
    ///  for one that is not loaded
    public bool Reload()
    {
      return Id != 0 && NativeReload(Id);
    }

    /// lets go. the asset is unloaded when nothing else holds it, no component has it and
    ///  the project's files do not reach it. a second call does nothing
    public void Release()
    {
      if (Id != 0)
      {
        NativeRelease(Id);
        Id = 0;
      }
    }

    public void Dispose()
    {
      Release();
    }
  }
#nullable disable
}
