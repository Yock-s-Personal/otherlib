using System;
using Other;

/// the keys, the pointer, the pads and the actions as a script reads them, for the suite
///  to put beside what Lua and a program were given. an action is asked for by its place
///  in the list here, since only numbers come in
public static class InputProbe
{
  private static readonly string[] actions = { "jump", "move", "look", "fire", "menu-back" };

  public static int KeyDown(int key) { return Input.IsKeyDown((KeyCode)key) ? 1 : 0; }
  public static int KeyPressed(int key) { return Input.IsKeyPressed((KeyCode)key) ? 1 : 0; }
  public static int KeyReleased(int key) { return Input.IsKeyReleased((KeyCode)key) ? 1 : 0; }
  public static int KeyIsNamed(int key) { return Enum.IsDefined(typeof(KeyCode), key) ? 1 : 0; }

  /// shift 1, ctrl 2, alt 4, super 8
  public static int Modifiers()
  {
    return (Input.Shift ? 1 : 0) | (Input.Ctrl ? 2 : 0) | (Input.Alt ? 4 : 0) | (Input.Super ? 8 : 0);
  }

  public static int TextIs(int which)
  {
    string wanted = which == 0 ? "" : "hé!";
    return Input.TextInput == wanted ? 1 : 0;
  }

  public static int MouseDown(int button) { return Input.IsMouseButtonDown((MouseButton)button) ? 1 : 0; }
  public static int MouseClicked(int button) { return Input.IsMouseButtonClicked((MouseButton)button) ? 1 : 0; }
  public static int MouseReleased(int button) { return Input.IsMouseButtonReleased((MouseButton)button) ? 1 : 0; }
  public static float MousePositionPart(int part) { return part == 0 ? Input.MousePosition.X : Input.MousePosition.Y; }
  public static float MouseDeltaPart(int part) { return part == 0 ? Input.MouseDelta.X : Input.MouseDelta.Y; }
  public static float MouseScrollPart(int part) { return part == 0 ? Input.MouseScroll.X : Input.MouseScroll.Y; }
  public static float MouseWheel() { return Input.MouseWheel; }

  public static int PadCount() { return Input.GamepadCount; }
  public static int PadConnected(int pad) { return Input.IsGamepadConnected(pad) ? 1 : 0; }
  public static int PadNameLength(int pad) { return Input.GamepadName(pad).Length; }
  public static int PadDown(int button, int pad) { return Input.IsGamepadButtonDown((GamepadButton)button, pad) ? 1 : 0; }
  public static int PadPressed(int button, int pad) { return Input.IsGamepadButtonPressed((GamepadButton)button, pad) ? 1 : 0; }
  public static int PadReleased(int button, int pad) { return Input.IsGamepadButtonReleased((GamepadButton)button, pad) ? 1 : 0; }
  public static float PadAxis(int axis, int pad) { return Input.GamepadAxisValue((GamepadAxis)axis, pad); }
  public static float PadStickPart(int stick, int pad, int part) { Vec2 at = Input.GamepadStick((Stick)stick, pad); return part == 0 ? at.X : at.Y; }
  public static float DeadZone(int axis, int pad) { return Input.GetDeadZone((GamepadAxis)axis, pad); }
  public static int SetDeadZone(int axis, int pad, float zone) { return Input.SetDeadZone((GamepadAxis)axis, zone, pad) ? 1 : 0; }

  public static int HasAction(int which) { return Input.HasAction(actions[which]) ? 1 : 0; }
  public static int ActionDown(int which) { return Input.IsActionDown(actions[which]) ? 1 : 0; }
  public static int ActionPressed(int which) { return Input.IsActionPressed(actions[which]) ? 1 : 0; }
  public static int ActionReleased(int which) { return Input.IsActionReleased(actions[which]) ? 1 : 0; }
  public static float ActionValuePart(int which, int part) { Vec2 value = Input.ActionValue2D(actions[which]); return part == 0 ? value.X : value.Y; }

  /// the actions of the list, as a game's script would make them. 1 when every one was
  ///  taken, else the place of the first call that was refused
  public static int MakeActions()
  {
    if (!Input.DefineAction("jump")) { return 2; }
    if (!Input.Bind("jump", KeyCode.Space)) { return 3; }
    if (!Input.Bind("jump", GamepadButton.South, 1)) { return 4; }
    if (!Input.DefineAction("move", ActionKind.Axis2D)) { return 5; }
    if (!Input.Bind("move", KeyCode.D, 1f, 0) || !Input.Bind("move", KeyCode.A, -1f, 0)) { return 6; }
    if (!Input.Bind("move", KeyCode.W, 1f, 1) || !Input.Bind("move", KeyCode.S, -1f, 1)) { return 7; }
    if (!Input.DefineAction("look", ActionKind.Axis2D)) { return 8; }
    if (!Input.Bind("look", MouseAxis.MoveX, 0.5f, 0) || !Input.Bind("look", MouseAxis.MoveY, 0.5f, 1)) { return 9; }
    if (!Input.DefineAction("fire")) { return 10; }
    if (!Input.Bind("fire", MouseButton.Left)) { return 11; }
    if (!Input.DefineAction("menu-back", ActionKind.Digital, "menu")) { return 12; }
    if (!Input.Bind("menu-back", KeyCode.Escape)) { return 13; }
    return 1;
  }

  /// what is refused: an action made twice, one bound that is not there, a second part
  ///  of an action that has one. 1 when each was refused
  public static int Refusals()
  {
    if (Input.DefineAction("jump")) { return 2; }
    if (Input.Bind("no-such-action", KeyCode.Space)) { return 3; }
    if (Input.Bind("jump", KeyCode.J, 1f, 1)) { return 4; }
    if (Input.Bind("jump", KeyCode.None)) { return 5; }
    if (Input.PushContext("no-such-context")) { return 6; }
    return 1;
  }

  public static int PushMenu() { return Input.PushContext("menu") ? 1 : 0; }
  public static int PopContext() { return Input.PopContext() ? 1 : 0; }
  public static int ContextIs(int which) { return Input.Context == (which == 0 ? "" : which == 1 ? "game" : "menu") ? 1 : 0; }

  public static int PointerLocked() { return Input.PointerLocked ? 1 : 0; }
  public static int SetPointerLocked(int locked) { Input.PointerLocked = locked != 0; return Input.PointerLocked ? 1 : 0; }
  public static int PointerHidden() { return Input.PointerHidden ? 1 : 0; }
  public static int SetPointerHidden(int hidden) { Input.PointerHidden = hidden != 0; return Input.PointerHidden ? 1 : 0; }
}
