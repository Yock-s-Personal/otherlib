using System.Collections.Generic;

namespace Other.Editor
{
  /// what the editor itself can make in a folder: one line a kind. each writes the first
  ///  file of its kind, and the kind's own window does the rest
  internal static class EngineAssetCreators
  {
    private static readonly List<AssetCreator> registered = new();

    public static void Register()
    {
      if (registered.Count > 0)
      {
        return;
      }
      /// the orders leave room between them for what a project puts there
      registered.Add(AssetCreators.Register("Material", ".oass", file => MaterialEdit.Create(file), 100));
      registered.Add(AssetCreators.Register("Animation Graph", ".oass", file => AnimationGraphEdit.Create(file), 200));
    }

    public static void Remove()
    {
      foreach (AssetCreator creator in registered)
      {
        creator.Dispose();
      }
      registered.Clear();
    }
  }
}
