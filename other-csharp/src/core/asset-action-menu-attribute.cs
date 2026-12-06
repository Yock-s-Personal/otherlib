using System;

namespace Other
{
  /// declares something the editor can do to a file of the project: an item in the menu of
  ///  a file in the Asset Browser. found when its assembly is loaded; there is no call to
  ///  write, and a game that has it asks nothing of it. it goes on a static method that is
  ///  given the file, and answers with nothing when it was done and otherwise with why it
  ///  was not: static string Run(Asset asset). with neither a Kind nor an Ending said, it
  ///  is in the menu of every file
  [AttributeUsage(AttributeTargets.Method, Inherited = false)]
  public sealed class AssetActionMenuAttribute : Attribute
  {
    private AssetKind kind = AssetKind.Other;

    /// what its item is called: "Bake". a '/' puts it in a menu under that one: "Tools/Bake"
    public string Menu { get; }
    /// the kind of file whose menu it is in. a file of no kind the engine knows is Other
    public AssetKind Kind
    {
      get { return kind; }
      set
      {
        kind = value;
        HasKind = true;
      }
    }
    /// whether a Kind was said
    public bool HasKind { get; private set; }
    /// what the name of a file it is for ends in: ".toml". empty for any
    public string Ending { get; set; } = "";
    /// the lower is the higher in the menu
    public int Order { get; set; }

    public AssetActionMenuAttribute(string menu)
    {
      Menu = menu;
    }
  }
}
