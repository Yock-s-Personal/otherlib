using OtherCsBindings;

namespace Other.UI
{
  /// where the buttons, checkboxes, selectables, text fields and menu items that scripts
  ///  draw were on the screen, by their labels: for a tool that points at them from
  ///  outside, as a test that uses the pointer does. nothing is kept unless it is on
  public static unsafe class ItemProbe
  {
    [NativeFunction("UINoteItems")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32, void> NativeNoteItems;
    [NativeFunction("UINotedItem")]
    internal static delegate* unmanaged[Cdecl]<byte*, int, float*, NativeBool32> NativeNotedItem;

    public static void Turn(bool on)
    {
      NativeNoteItems(on);
    }

    /// an item drawn last frame under that label, as it was given to the widget: the
    ///  first of them for 0, the next for 1. where it is, is on the desktop. false when
    ///  there was none
    public static bool TryFind(string label, int which, out Vec2 min, out Vec2 max)
    {
      using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
      float* rectangle = stackalloc float[4];
      bool found = NativeNotedItem(label_utf8.Pointer, which, rectangle);
      min = found ? new Vec2(rectangle[0], rectangle[1]) : default;
      max = found ? new Vec2(rectangle[2], rectangle[3]) : default;
      return found;
    }
  }
}
