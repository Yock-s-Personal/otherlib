using System;

namespace Other
{
  public class NativeFieldAttribute : Attribute
  {
    public string Name { get; }

    /// a field by its name, or one inside a struct by the way down to it with a '.' at
    ///  each step: "settings.friction"
    public UInt64 Id
    {
      get
      {
        string[] steps = Name.Split('.');
        UInt64 id = Fnv.Hash(steps[0]);
        for (int i = 1; i < steps.Length; i++)
        {
          id = PathId(id, Fnv.Hash(steps[i]));
        }
        return id;
      }
    }

    public NativeFieldAttribute(string name)
    {
      Name = name;
    }

    /// the engine's own sum for a field inside another (component_reach::path_id)
    private static UInt64 PathId(UInt64 outer, UInt64 inner)
    {
      unchecked
      {
        return outer ^ (inner + 0x9e3779b97f4a7c15ul + (outer << 6) + (outer >> 2));
      }
    }
  }
}
