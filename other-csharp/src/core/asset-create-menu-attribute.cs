using System;

namespace Other
{
  /// declares something the editor can make in a folder of the project: an item where new
  ///  things are made in the Asset Browser. found when its assembly is loaded; there is no
  ///  call to write, and a game that has it asks nothing of it. it goes on a static method
  ///  that is given the whole file to write, and answers with nothing when the file was
  ///  written and otherwise with why it was not: static string Make(string file). editor
  ///  code may put it on a class that derives AssetCreateDialog instead
  [AttributeUsage(AttributeTargets.Method | AttributeTargets.Class, Inherited = false)]
  public sealed class AssetCreateMenuAttribute : Attribute
  {
    /// what its item is called: "Loot Table". a '/' puts it in a menu under that one:
    ///  "Data/Loot Table"
    public string Menu { get; }
    /// what the name of the file ends in: ".toml". empty for what is not one file of a kind
    public string Ending { get; set; } = "";
    /// the lower is the higher in the menu
    public int Order { get; set; }

    public AssetCreateMenuAttribute(string menu)
    {
      Menu = menu;
    }
  }
}
