using System;
using OtherCsBindings;

namespace Other
{
  /// gives a static method a name the engine and its editor know it by, so that it can be
  ///  hooked to something of the engine's by that name and not by where it is written:
  ///  [CallbackBinding("Levels.Begin")]. what it is hooked to says what it has to take: an
  ///  edge of the scene graph takes a method of the two scenes' names, or of nothing.
  ///  Callbacks lists the methods that are marked
  [AttributeUsage(AttributeTargets.Method, AllowMultiple = true)]
  public class CallbackBindingAttribute : Attribute
  {
    /// the name as the engine reads it
    public NativeString BindingName;
    /// the name the method is hooked by
    public string Name { get; }

    public CallbackBindingAttribute(string binding_name)
    {
      Name = binding_name;
      BindingName = new NativeString(binding_name);
    }
  }
}
