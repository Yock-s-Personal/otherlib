namespace Other
{
  /// whether a tag can be put on an object, and why not
  /// \note the engine's tag_answer is the same list in the same order
  public enum TagAnswer : uint
  {
    Yes = 0,
    /// the text is nothing a tag can be
    NotATag,
    /// the object has it already
    HasIt,
    /// the object does not have what the tag needs
    DoesNotFit,
    /// as many objects of the scene have it as can
    TooMany,
  }

  /// a tag there is to choose: one the engine or a project has a rule for, or one an object
  ///  of the scene has
  public sealed class TagInfo
  {
    public string Name { get; }
    /// how many objects of a scene can have it. 0 for any number
    public int Most { get; }
    /// what it is for. empty for a tag with no rule
    public string Says { get; }

    public TagInfo(string name, int most, string says)
    {
      Name = name;
      Most = most;
      Says = says;
    }
  }

  public static class ObjectTags
  {
    /// the camera the scene is seen through
    public const string kMainCamera = "main-camera";
    /// the directional light that lights through the sky and casts the shadow
    public const string kSun = "sun";
  }
}
