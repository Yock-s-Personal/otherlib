using System;
using System.Numerics;
using OtherCsBindings;

namespace Other
{
  /// the keys, the pointer, the pads and the actions as a game is given them. in the
  ///  editor a game has the keys while its view was the last thing clicked and no field
  ///  is typed into, and the pointer while it is over the view or locked
  public static class Input
  {
    [NativeFunction("InputIsKeyDown")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeIsKeyDown;
    [NativeFunction("InputIsKeyPressed")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeIsKeyPressed;
    [NativeFunction("InputIsKeyReleased")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeIsKeyReleased;
    [NativeFunction("InputGetModifiers")]
    internal static unsafe delegate* unmanaged[Cdecl]<int> NativeGetModifiers;
    [NativeFunction("InputGetText")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*> NativeGetText;
    [NativeFunction("InputIsMouseButtonDown")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeIsMouseButtonDown;
    [NativeFunction("InputIsMouseButtonClicked")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeIsMouseButtonClicked;
    [NativeFunction("InputIsMouseButtonReleased")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeIsMouseButtonReleased;
    [NativeFunction("InputGetMousePosition")]
    internal static unsafe delegate* unmanaged[Cdecl]<float*, float*, void> NativeGetMousePosition;
    [NativeFunction("InputGetMouseDelta")]
    internal static unsafe delegate* unmanaged[Cdecl]<float*, float*, void> NativeGetMouseDelta;
    [NativeFunction("InputGetMouseWheel")]
    internal static unsafe delegate* unmanaged[Cdecl]<float> NativeGetMouseWheel;
    [NativeFunction("InputGetMouseScroll")]
    internal static unsafe delegate* unmanaged[Cdecl]<float*, float*, void> NativeGetMouseScroll;
    [NativeFunction("InputGamepadCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<int> NativeGamepadCount;
    [NativeFunction("InputGamepadConnected")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeGamepadConnected;
    [NativeFunction("InputGamepadName")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, byte*> NativeGamepadName;
    [NativeFunction("InputGamepadButton")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, int, NativeBool32> NativeGamepadButton;
    [NativeFunction("InputGamepadAxis")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, float> NativeGamepadAxis;
    [NativeFunction("InputGamepadStick")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, float*, float*, void> NativeGamepadStick;
    [NativeFunction("InputGetDeadZone")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, float> NativeGetDeadZone;
    [NativeFunction("InputSetDeadZone")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, int, float, NativeBool32> NativeSetDeadZone;
    [NativeFunction("InputHasAction")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeHasAction;
    [NativeFunction("InputAction")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, NativeBool32> NativeAction;
    [NativeFunction("InputActionValue")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float*, float*, void> NativeActionValue;
    [NativeFunction("InputDefineAction")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, byte*, NativeBool32> NativeDefineAction;
    [NativeFunction("InputBind")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, int, int, float, int, NativeBool32> NativeBind;
    [NativeFunction("InputChangeContext")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, byte*, NativeBool32> NativeChangeContext;
    [NativeFunction("InputGetContext")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*> NativeGetContext;
    [NativeFunction("InputGetPointer")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32> NativeGetPointer;
    [NativeFunction("InputSetPointer")]
    internal static unsafe delegate* unmanaged[Cdecl]<int, NativeBool32, NativeBool32> NativeSetPointer;

    private const int kDown = 0;
    private const int kPressed = 1;
    private const int kReleased = 2;

    public static bool IsKeyDown(KeyCode key) { unsafe { return NativeIsKeyDown((int)key); } }
    /// down this frame and not the one before
    public static bool IsKeyPressed(KeyCode key) { unsafe { return NativeIsKeyPressed((int)key); } }
    public static bool IsKeyReleased(KeyCode key) { unsafe { return NativeIsKeyReleased((int)key); } }

    /// either of the two keys
    public static bool Shift { get { unsafe { return (NativeGetModifiers() & 1) != 0; } } }
    public static bool Ctrl { get { unsafe { return (NativeGetModifiers() & 2) != 0; } } }
    public static bool Alt { get { unsafe { return (NativeGetModifiers() & 4) != 0; } } }
    public static bool Super { get { unsafe { return (NativeGetModifiers() & 8) != 0; } } }

    /// what was typed this frame, as the keyboard's layout makes it
    public static string TextInput { get { unsafe { return Utf8Arg.Read(NativeGetText()); } } }

    public static bool IsMouseButtonDown(MouseButton button) { unsafe { return NativeIsMouseButtonDown((int)button); } }
    public static bool IsMouseButtonClicked(MouseButton button) { unsafe { return NativeIsMouseButtonClicked((int)button); } }
    public static bool IsMouseButtonReleased(MouseButton button) { unsafe { return NativeIsMouseButtonReleased((int)button); } }

    /// in the game's own picture, from its top left
    public static Vec2 MousePosition
    {
      get
      {
        float x = 0, y = 0;
        unsafe { NativeGetMousePosition(&x, &y); }
        return new Vec2(x, y);
      }
    }

    /// how far it moved this frame. while the pointer is locked this is the mouse's move
    public static Vec2 MouseDelta
    {
      get
      {
        float x = 0, y = 0;
        unsafe { NativeGetMouseDelta(&x, &y); }
        return new Vec2(x, y);
      }
    }

    /// the wheel that turns up and down
    public static float MouseWheel
    {
      get { unsafe { return NativeGetMouseWheel(); } }
    }

    /// both wheels: X the one that turns sideways, Y the one up and down
    public static Vec2 MouseScroll
    {
      get
      {
        float x = 0, y = 0;
        unsafe { NativeGetMouseScroll(&x, &y); }
        return new Vec2(x, y);
      }
    }

    /// pads are numbered from 0, in the order they came, and there are four at most
    public static int GamepadCount { get { unsafe { return NativeGamepadCount(); } } }
    public static bool IsGamepadConnected(int pad = 0) { unsafe { return NativeGamepadConnected(pad); } }
    public static string GamepadName(int pad = 0) { unsafe { return Utf8Arg.Read(NativeGamepadName(pad)); } }
    public static bool IsGamepadButtonDown(GamepadButton button, int pad = 0) { unsafe { return NativeGamepadButton((int)button, pad, kDown); } }
    public static bool IsGamepadButtonPressed(GamepadButton button, int pad = 0) { unsafe { return NativeGamepadButton((int)button, pad, kPressed); } }
    public static bool IsGamepadButtonReleased(GamepadButton button, int pad = 0) { unsafe { return NativeGamepadButton((int)button, pad, kReleased); } }
    /// -1 to 1 for a stick's axis and 0 to 1 for a trigger, with the dead zone taken off
    public static float GamepadAxisValue(GamepadAxis axis, int pad = 0) { unsafe { return NativeGamepadAxis((int)axis, pad); } }

    public static Vec2 GamepadStick(Stick stick, int pad = 0)
    {
      float x = 0, y = 0;
      unsafe { NativeGamepadStick((int)stick, pad, &x, &y); }
      return new Vec2(x, y);
    }

    /// a pad's dead zone, for its sticks or its triggers by which the axis is
    public static float GetDeadZone(GamepadAxis axis, int pad = 0) { unsafe { return NativeGetDeadZone((int)axis, pad); } }
    /// 0 to 0.95. false when it was refused
    public static bool SetDeadZone(GamepadAxis axis, float zone, int pad = 0) { unsafe { return NativeSetDeadZone((int)axis, pad, zone); } }

    public static bool HasAction(string action) { return ActionAsked(action, -1); }
    public static bool IsActionDown(string action) { return ActionAsked(action, kDown); }
    public static bool IsActionPressed(string action) { return ActionAsked(action, kPressed); }
    public static bool IsActionReleased(string action) { return ActionAsked(action, kReleased); }
    public static float ActionValue(string action) { return ActionValue2D(action).X; }

    public static Vec2 ActionValue2D(string action)
    {
      float x = 0, y = 0;
      unsafe
      {
        using var action_utf8 = new Utf8Arg(action ?? "", stackalloc byte[Utf8Arg.StackSize]);
        NativeActionValue(action_utf8.Pointer, &x, &y);
      }
      return new Vec2(x, y);
    }

    /// an action this game's script makes, for as long as the play lasts. with no context
    ///  it is in the game's own, which is there from the first action on; in a context
    ///  that is named it is read once the context is pushed. false when it was refused,
    ///  with why in the log
    public static bool DefineAction(string action, ActionKind kind = ActionKind.Digital, string context = null)
    {
      unsafe
      {
        using var action_utf8 = new Utf8Arg(action ?? "", stackalloc byte[Utf8Arg.StackSize]);
        using var context_utf8 = new Utf8Arg(context ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeDefineAction(action_utf8.Pointer, (int)kind, context_utf8.Pointer);
      }
    }

    /// a key bound to an action. for an axis, scale is what the key adds while it is down
    ///  (-1 for the key that goes the other way) and part is 1 for the second axis of two
    public static bool Bind(string action, KeyCode key, float scale = 1f, int part = 0) { return Bound(action, 0, (int)key, -1, scale, part); }
    public static bool Bind(string action, MouseButton button) { return Bound(action, 1, (int)button, -1, 1f, 0); }
    /// what the mouse gives is pixels moved and wheel steps turned, not -1 to 1
    public static bool Bind(string action, MouseAxis axis, float scale = 1f, int part = 0) { return Bound(action, 2, (int)axis, -1, scale, part); }
    /// pad -1 is the first pad there is
    public static bool Bind(string action, GamepadButton button, int pad = -1) { return Bound(action, 3, (int)button, pad, 1f, 0); }
    public static bool Bind(string action, GamepadAxis axis, int pad = -1, float scale = 1f, int part = 0) { return Bound(action, 4, (int)axis, pad, scale, part); }

    /// contexts a script made: the one on top is read first, and what it does not have
    ///  is read from the ones under it
    public static bool PushContext(string context) { return ContextChanged(0, context); }
    public static bool PopContext() { return ContextChanged(1, ""); }
    public static bool SwitchContext(string context) { return ContextChanged(2, context); }
    /// the script's context on top, "" for none
    public static string Context { get { unsafe { return Utf8Arg.Read(NativeGetContext()); } } }

    /// held where it is and hidden, and MouseDelta is the mouse's move. in the editor
    ///  Escape gives it back, and Stop does
    public static bool PointerLocked
    {
      get { unsafe { return NativeGetPointer(0); } }
      set { unsafe { NativeSetPointer(0, value); } }
    }

    public static bool PointerHidden
    {
      get { unsafe { return NativeGetPointer(1); } }
      set { unsafe { NativeSetPointer(1, value); } }
    }

    private static bool ActionAsked(string action, int what)
    {
      unsafe
      {
        using var action_utf8 = new Utf8Arg(action ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return what < 0 ? NativeHasAction(action_utf8.Pointer) : NativeAction(action_utf8.Pointer, what);
      }
    }

    private static bool Bound(string action, int from, int code, int pad, float scale, int part)
    {
      unsafe
      {
        using var action_utf8 = new Utf8Arg(action ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeBind(action_utf8.Pointer, from, code, pad, scale, part);
      }
    }

    private static bool ContextChanged(int what, string context)
    {
      unsafe
      {
        using var context_utf8 = new Utf8Arg(context ?? "", stackalloc byte[Utf8Arg.StackSize]);
        return NativeChangeContext(what, context_utf8.Pointer);
      }
    }
  }

  public enum MouseButton
  {
    Left = 0,
    Right = 1,
    Middle = 2,
    Extra1 = 3,
    Extra2 = 4,
  }

  public enum MouseAxis
  {
    MoveX = 0,
    MoveY = 1,
    ScrollX = 2,
    ScrollY = 3,
  }

  /// by where a button is: South is Xbox's A and PlayStation's cross
  public enum GamepadButton
  {
    South = 0,
    East = 1,
    West = 2,
    North = 3,
    LeftBumper = 4,
    RightBumper = 5,
    Back = 6,
    Start = 7,
    Guide = 8,
    LeftStick = 9,
    RightStick = 10,
    DpadUp = 11,
    DpadDown = 12,
    DpadLeft = 13,
    DpadRight = 14,
    Misc1 = 15,
  }

  public enum GamepadAxis
  {
    LeftStickX = 0,
    LeftStickY = 1,
    RightStickX = 2,
    RightStickY = 3,
    LeftTrigger = 4,
    RightTrigger = 5,
  }

  public enum Stick
  {
    Left = 0,
    Right = 1,
  }

  public enum ActionKind
  {
    /// down or not
    Digital = 0,
    /// one number, -1 to 1
    Axis = 1,
    /// two numbers
    Axis2D = 2,
  }

  /// a key by what it is, whatever the keyboard's layout: the engine's own list and its
  ///  numbers. a field of this kind is saved by the key's name
  public enum KeyCode
  {
    None = 0,

    A = 1, B = 2, C = 3, D = 4, E = 5, F = 6, G = 7, H = 8, I = 9, J = 10, K = 11, L = 12, M = 13,
    N = 14, O = 15, P = 16, Q = 17, R = 18, S = 19, T = 20, U = 21, V = 22, W = 23, X = 24, Y = 25, Z = 26,

    Num0 = 27, Num1 = 28, Num2 = 29, Num3 = 30, Num4 = 31, Num5 = 32, Num6 = 33, Num7 = 34, Num8 = 35, Num9 = 36,

    F1 = 37, F2 = 38, F3 = 39, F4 = 40, F5 = 41, F6 = 42, F7 = 43, F8 = 44, F9 = 45, F10 = 46, F11 = 47, F12 = 48,

    Escape = 49, Tab = 50, CapsLock = 51, Space = 52, Enter = 53, Return = 53, Backspace = 54, Delete = 55, Insert = 56,
    Home = 57, End = 58, PageUp = 59, PageDown = 60, Up = 61, Down = 62, Left = 63, Right = 64,

    LeftShift = 65, RightShift = 66, LeftCtrl = 67, RightCtrl = 68, LeftAlt = 69, RightAlt = 70, LeftSuper = 71, RightSuper = 72,

    GraveAccent = 73, Minus = 74, Equals = 75, LeftBracket = 76, RightBracket = 77, Backslash = 78,
    Semicolon = 79, Apostrophe = 80, Comma = 81, Period = 82, Slash = 83,

    Numpad0 = 84, Numpad1 = 85, Numpad2 = 86, Numpad3 = 87, Numpad4 = 88, Numpad5 = 89, Numpad6 = 90, Numpad7 = 91,
    Numpad8 = 92, Numpad9 = 93, NumpadEnter = 94, NumpadPlus = 95, NumpadMinus = 96, NumpadMultiply = 97, NumpadDivide = 98,
    NumpadDecimal = 99, NumLock = 100,

    PrintScreen = 101, ScrollLock = 102, Pause = 103, Menu = 104,
  }
}
