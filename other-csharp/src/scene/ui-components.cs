using System;
using OtherCsBindings;

namespace Other
{
#nullable enable
  /// where a canvas is drawn
  public enum CanvasSpace : uint
  {
    /// over the game's picture
    Screen = 0,
    /// in the world, where its object is
    World = 1,
  }

  /// what a canvas in the world is to the world. one on the screen is always the game's UI
  public enum CanvasLayer : uint
  {
    /// the game's UI at a place in the world, a marker or a name over a head: drawn over
    ///  the finished picture in its own colours, with nothing of the world in front of it
    GameUI = 0,
    /// a thing of the world, a sign or an effect: hidden by what is in front of it and
    ///  tinted by glass
    InWorld = 1,
  }

  public enum TextAlign : uint
  {
    Left = 0,
    Center,
    Right,
  }

  public enum TextVerticalAlign : uint
  {
    Top = 0,
    Middle,
    Bottom,
  }

  /// the language a function a click runs is written in
  public enum UIFunctionLanguage : int
  {
    CSharp = 0,
    Lua = 1,
    Ocmd = 2,
  }

  /// what the objects under its object are laid out in and drawn on. on the screen its
  ///  size and where its bottom left corner is are shares of the game's picture. in the
  ///  world its size is in the world's units, its middle is where its object is, and it
  ///  is read from the side its z points to
  [NativeComponent("ui_canvas_component")]
  public class UICanvas : Component
  {
    public UICanvas(ulong object_id)
      : base(object_id)
    {
    }

    [NativeField("space")]
    public CanvasSpace Space { get => (CanvasSpace)GetU32(); set => SetU32((uint)value); }
    [NativeField("size")]
    public Vec2 Size { get => GetVec2(); set => SetVec2(value); }
    [NativeField("position")]
    public Vec2 Position { get => GetVec2(); set => SetVec2(value); }
    /// how many of the canvas's units the picture's height is; 0 for a unit a pixel. in
    ///  the world, how many its own height is; 0 for a unit of the world
    [NativeField("reference_height")]
    public float ReferenceHeight { get => GetF32(); set => SetF32(value); }
    [NativeField("layer")]
    public CanvasLayer Layer { get => (CanvasLayer)GetU32(); set => SetU32((uint)value); }
    /// in the world, on top of its object's transform: moved, turned by these degrees
    ///  and sized
    [NativeField("local_position")]
    public Vec3 LocalPosition { get => GetVec3(); set => SetVec3(value); }
    [NativeField("local_rotation")]
    public Vec3 LocalRotation { get => GetVec3(); set => SetVec3(value); }
    [NativeField("local_scale")]
    public Vec3 LocalScale { get => GetVec3(); set => SetVec3(value); }
    /// a canvas of a higher number is drawn over one of a lower
    [NativeField("order")]
    public int Order { get => GetI32(); set => SetI32(value); }
    [NativeField("visible")]
    public bool Visible { get => GetBool(); set => SetBool(value); }
  }

  /// a rectangle inside its parent's: each anchor a point of the parent's rectangle, each
  ///  offset how far its own corner is from that point, in the canvas's units
  [NativeComponent("ui_rect_component")]
  public class UIRect : Component
  {
    public UIRect(ulong object_id)
      : base(object_id)
    {
    }

    [NativeField("anchor_min")]
    public Vec2 AnchorMin { get => GetVec2(); set => SetVec2(value); }
    [NativeField("anchor_max")]
    public Vec2 AnchorMax { get => GetVec2(); set => SetVec2(value); }
    [NativeField("offset_min")]
    public Vec2 OffsetMin { get => GetVec2(); set => SetVec2(value); }
    [NativeField("offset_max")]
    public Vec2 OffsetMax { get => GetVec2(); set => SetVec2(value); }
  }

  /// a picture over its object's rectangle: its texture times its tint, or the tint alone
  [NativeComponent("ui_image_component")]
  public class UIImage : Component
  {
    [NativeFunction("GameUIGetImageTexture")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGetTexture;
    [NativeFunction("GameUISetImageTexture")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeSetTexture;

    public UIImage(ulong object_id)
      : base(object_id)
    {
    }

    /// the texture's file, by its path; "" for none
    public string Texture
    {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeGetTexture(ObjectId));
        }
      }
      set
      {
        unsafe
        {
          using var value_utf8 = new Utf8Arg(value ?? "", stackalloc byte[Utf8Arg.StackSize]);
          NativeSetTexture(ObjectId, value_utf8.Pointer);
        }
      }
    }

    /// the texture, from one a script holds; null for none
    [NativeField("texture_asset_id")]
    public AssetHold? TextureAsset { set => SetAsset(value); }

    [NativeField("tint")]
    public Vec4 Tint { get => GetVec4(); set => SetVec4(value); }
    [NativeField("visible")]
    public bool Visible { get => GetBool(); set => SetBool(value); }
  }

  /// a string drawn in its object's rectangle
  [NativeComponent("ui_text_component")]
  public class UIText : Component
  {
    [NativeFunction("GameUIGetTextFont")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*> NativeGetFont;
    [NativeFunction("GameUISetTextFont")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, byte*, void> NativeSetFont;

    public UIText(ulong object_id)
      : base(object_id)
    {
    }

    [NativeField("text")]
    public string Text { get => GetNativeString(); set => SetNativeString(value); }

    /// the font's file, by its path; "" for the engine's own
    public string Font
    {
      get
      {
        unsafe
        {
          return Utf8Arg.Read(NativeGetFont(ObjectId));
        }
      }
      set
      {
        unsafe
        {
          using var value_utf8 = new Utf8Arg(value ?? "", stackalloc byte[Utf8Arg.StackSize]);
          NativeSetFont(ObjectId, value_utf8.Pointer);
        }
      }
    }

    /// the font, from one a script holds; null for the engine's own
    [NativeField("font_asset_id")]
    public AssetHold? FontAsset { set => SetAsset(value); }

    /// the height of an em, in the canvas's units
    [NativeField("size")]
    public float Size { get => GetF32(); set => SetF32(value); }
    [NativeField("color")]
    public Vec4 Color { get => GetVec4(); set => SetVec4(value); }
    [NativeField("align")]
    public TextAlign Align { get => (TextAlign)GetU32(); set => SetU32((uint)value); }
    [NativeField("vertical")]
    public TextVerticalAlign VerticalAlign { get => (TextVerticalAlign)GetU32(); set => SetU32((uint)value); }
    [NativeField("wrap")]
    public bool Wrap { get => GetBool(); set => SetBool(value); }
    [NativeField("visible")]
    public bool Visible { get => GetBool(); set => SetBool(value); }
  }

  /// makes its object's rectangle something the pointer presses while the scene plays
  [NativeComponent("ui_button_component")]
  public class UIButton : Component
  {
    [NativeFunction("GameUIButtonFunctionCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int> NativeFunctionCount;
    [NativeFunction("GameUIButtonFunctionAt")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, int*, byte*> NativeFunctionAt;
    [NativeFunction("GameUIButtonAddFunction")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, byte*, void> NativeAddFunction;
    [NativeFunction("GameUIButtonRemoveFunction")]
    internal static unsafe delegate* unmanaged[Cdecl]<UInt64, int, void> NativeRemoveFunction;

    /// the functions a click runs, in the order they are run
    public int FunctionCount { get { unsafe { return NativeFunctionCount(ObjectId); } } }

    public string FunctionAt(int index, out UIFunctionLanguage language)
    {
      unsafe
      {
        int written_in = 0;
        string name = Utf8Arg.Read(NativeFunctionAt(ObjectId, index, &written_in));
        language = (UIFunctionLanguage)written_in;
        return name;
      }
    }

    /// a C# function is named by what [CallbackBinding] calls it, or by its type's full
    ///  name and its own; it takes the SceneObject that was clicked, or nothing
    public void AddFunction(UIFunctionLanguage language, string name)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name ?? "", stackalloc byte[Utf8Arg.StackSize]);
        NativeAddFunction(ObjectId, (int)language, name_utf8.Pointer);
      }
    }

    public void RemoveFunctionAt(int index) { unsafe { NativeRemoveFunction(ObjectId, index); } }

    public UIButton(ulong object_id)
      : base(object_id)
    {
    }

    [NativeField("interactable")]
    public bool Interactable { get => GetBool(); set => SetBool(value); }
    [NativeField("normal")]
    public Vec4 Normal { get => GetVec4(); set => SetVec4(value); }
    [NativeField("hovered")]
    public Vec4 Hovered { get => GetVec4(); set => SetVec4(value); }
    [NativeField("pressed")]
    public Vec4 Pressed { get => GetVec4(); set => SetVec4(value); }
    /// its tint while it has the focus and the keys or a gamepad were used last
    [NativeField("focused")]
    public Vec4 Focused { get => GetVec4(); set => SetVec4(value); }
    [NativeField("disabled")]
    public Vec4 Disabled { get => GetVec4(); set => SetVec4(value); }

    /// the pointer is over this button, and a press that began on it is still held
    public bool IsHovered => GameUI.HoveredButton?.ObjectID == ObjectId;
    public bool IsPressed => GameUI.PressedButton?.ObjectID == ObjectId;
    public bool IsFocused => GameUI.FocusedButton?.ObjectID == ObjectId;
  }
#nullable disable
}
