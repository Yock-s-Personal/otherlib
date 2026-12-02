using System.Collections.Generic;
using Other;
using Other.Editor;

/// what the suite asks about the objects of the game's UI as the editor makes them, an
///  object's place among its siblings, and the functions a button names
public static class UIEditProbe
{
  /// bit 0 a button made at the top of the scene is under a canvas made for it, bit 1 it
  ///  has a rectangle, a picture and a button, bit 2 its one child is its words, bit 3 an
  ///  image made under that canvas is a child of it and no second canvas is made, bit 4 a
  ///  text made under the image is its child, bit 5 a canvas made is at the top with a
  ///  canvas component and no rectangle
  public static int Made()
  {
    int answer = 0;
    SceneObject button = UIObjects.Create(UIObjects.Kind.Button, null);
    SceneObject? canvas = button.Parent;
    if (canvas != null && canvas.HasComponent<UICanvas>() && canvas.Name == "Canvas") { answer |= 1; }
    if (button.HasComponent<UIRect>() && button.HasComponent<UIImage>() && button.HasComponent<UIButton>()) { answer |= 2; }
    IReadOnlyList<SceneObject> under = button.Children;
    if (under.Count == 1 && under[0].Name == "Label" && under[0].HasComponent<UIText>() && under[0].GetComponent<UIText>().Text == "Button") { answer |= 4; }

    SceneObject image = UIObjects.Create(UIObjects.Kind.Image, canvas);
    if (canvas != null && image.Parent != null && image.Parent.ObjectID == canvas.ObjectID && image.HasComponent<UIImage>()) { answer |= 8; }
    SceneObject text = UIObjects.Create(UIObjects.Kind.Text, image);
    if (text.Parent != null && text.Parent.ObjectID == image.ObjectID && text.HasComponent<UIText>() && text.HasComponent<UIRect>()) { answer |= 16; }

    SceneObject alone = UIObjects.Create(UIObjects.Kind.Canvas, null);
    if (alone.HasComponent<UICanvas>() && !alone.HasComponent<UIRect>() && !UIObjects.IsInCanvas(SceneObject.Find("First")) && UIObjects.IsInCanvas(alone)) { answer |= 32; }
    return answer;
  }

  /// as the object editor adds a component. bit 0 a button added to a bare object under
  ///  a canvas, where no rectangle is above it, is given one of a button's size about
  ///  the middle and a picture, bit 1 a text added to a bare object under that button
  ///  uses the button's rectangle and is given none, and is made dark, being written
  ///  on white, bit 2 an image added to an object that has a rectangle leaves the
  ///  rectangle as it was, bit 3 a rectangle added alone is given nothing, bit 4 the
  ///  canvas of each is the canvas above it and of an object under none is none, bit 5
  ///  a button added under a rectangle with a picture is given neither, and is seen on
  ///  that picture, bit 6 given a rectangle of its own it fills the one above it, bit 7
  ///  a picture added under a rectangle is given one of its own, which fills that one
  public static int Completed()
  {
    int answer = 0;
    SceneObject canvas = UIObjects.Create(UIObjects.Kind.Canvas, null);
    SceneObject button = SceneObject.Create("Bare Button", canvas);
    button.AddComponent<UIButton>();
    UIObjects.Complete(button, "UI Button");
    if (button.HasComponent<UIRect>() && button.HasComponent<UIImage>())
    {
      UIRect area = button.GetComponent<UIRect>();
      Vec2 size = area.OffsetMax - area.OffsetMin;
      if (area.AnchorMin.X == 0.5f && area.AnchorMax.Y == 0.5f && size.X == 320f && size.Y == 96f) { answer |= 1; }
    }

    SceneObject words = SceneObject.Create("Bare Text", button);
    words.AddComponent<UIText>();
    UIObjects.Complete(words, "UI Text");
    if (!words.HasComponent<UIRect>() && !words.HasComponent<UIImage>() && UIObjects.RectangleOf(words)?.ObjectID == button.ObjectID)
    {
      bool dark = words.GetComponent<UIText>().Color.X < 0.5f && !UIObjects.SameColourAsWhatIsUnder(words);
      words.GetComponent<UIText>().Color = new Vec4(1f, 1f, 1f, 1f);
      bool unseen = UIObjects.SameColourAsWhatIsUnder(words);
      if (dark && unseen && UIObjects.PlacedByLayout(words)) { answer |= 2; }
    }

    SceneObject placed = SceneObject.Create("Placed", canvas);
    placed.AddComponent<UIRect>();
    UIRect own = placed.GetComponent<UIRect>();
    own.OffsetMin = new Vec2(3f, 4f);
    UIObjects.Complete(placed, "UI Rectangle");
    bool alone = !placed.HasComponent<UIImage>() && !placed.HasComponent<UIText>();
    placed.AddComponent<UIImage>();
    UIObjects.Complete(placed, "UI Image");
    UIRect kept = placed.GetComponent<UIRect>();
    if (kept.OffsetMin.X == 3f && kept.OffsetMin.Y == 4f && kept.AnchorMax.X == 1f) { answer |= 4; }
    if (alone) { answer |= 8; }

    /// a picture added under a rectangle has one of its own, which begins as that one
    SceneObject painted = SceneObject.Create("Painted", placed);
    painted.AddComponent<UIImage>();
    UIObjects.Complete(painted, "UI Image");
    if (painted.HasComponent<UIRect>())
    {
      UIRect begun = painted.GetComponent<UIRect>();
      if (begun.AnchorMin.X == 0f && begun.AnchorMin.Y == 0f && begun.AnchorMax.X == 1f && begun.AnchorMax.Y == 1f && begun.OffsetMin.X == 0f && begun.OffsetMax.Y == 0f) { answer |= 128; }
    }
    painted.Destroy();

    SceneObject press = SceneObject.Create("Press", placed);
    press.AddComponent<UIButton>();
    UIObjects.Complete(press, "UI Button");
    if (!press.HasComponent<UIRect>() && !press.HasComponent<UIImage>() && UIObjects.PictureUnder(press)?.ObjectID == placed.ObjectID) { answer |= 32; }
    UIObjects.GiveRectangle(press, "UI Button");
    if (press.HasComponent<UIRect>())
    {
      UIRect filled = press.GetComponent<UIRect>();
      if (filled.AnchorMin.X == 0f && filled.AnchorMax.X == 1f && filled.AnchorMax.Y == 1f && filled.OffsetMin.X == 0f && filled.OffsetMax.Y == 0f) { answer |= 64; }
    }

    SceneObject stray = SceneObject.Create("Stray");
    SceneObject? of_words = UIObjects.CanvasOf(words);
    if (of_words != null && of_words.ObjectID == canvas.ObjectID && UIObjects.CanvasOf(stray) == null && UIObjects.CanvasOf(canvas)?.ObjectID == canvas.ObjectID) { answer |= 16; }
    return answer;
  }

  /// bit 0 a button made in one edit is gone, with its canvas and its words, after one
  ///  undo, bit 1 and back after one redo
  public static int MadeIsOneStep()
  {
    int answer = 0;
    using (Edits.Begin("Create Button"))
    {
      UIObjects.Create(UIObjects.Kind.Button, null);
    }
    bool there = SceneObject.Find("Button") != null && SceneObject.Find("Label") != null && SceneObject.Find("Canvas") != null;
    Edits.Undo();
    if (there && SceneObject.Find("Button") == null && SceneObject.Find("Label") == null && SceneObject.Find("Canvas") == null) { answer |= 1; }
    Edits.Redo();
    if (SceneObject.Find("Button") != null && SceneObject.Find("Label") != null && SceneObject.Find("Canvas") != null) { answer |= 2; }
    return answer;
  }

  private static string Order(SceneObject parent)
  {
    string order = "";
    foreach (SceneObject child in parent.Children)
    {
      order += child.Name;
    }
    return order;
  }

  /// bit 0 the last of three children moved up is the middle one, bit 1 it stops at the
  ///  top and says it did not move, bit 2 an undo puts the order back, bit 3 a redo makes
  ///  the move again
  public static int Reordered()
  {
    int answer = 0;
    SceneObject parent = SceneObject.Create("Shelf");
    SceneObject.Create("A", parent);
    SceneObject.Create("B", parent);
    SceneObject c = SceneObject.Create("C", parent);
    using (Edits.Begin("Settle"))
    {
    }

    using (Edits.Begin("Move Up"))
    {
      if (c.MoveAmongSiblings(-1) && Order(parent) == "ACB") { answer |= 1; }
    }
    Edits.Undo();
    if (Order(SceneObject.Find("Shelf")) == "ABC") { answer |= 4; }
    Edits.Redo();
    SceneObject shelf = SceneObject.Find("Shelf");
    if (Order(shelf) == "ACB") { answer |= 8; }

    SceneObject first = SceneObject.Find("A");
    if (!first.MoveAmongSiblings(-1) && Order(shelf) == "ACB") { answer |= 2; }
    return answer;
  }

  /// bit 0 a new button has no functions, bit 1 two that are added are read back with
  ///  their languages in the order they were added, bit 2 the first taken out leaves the
  ///  second, bit 3 a place that is none reads as nothing and takes nothing out
  public static int Functions()
  {
    int answer = 0;
    SceneObject made = UIObjects.Create(UIObjects.Kind.Button, null);
    UIButton button = made.GetComponent<UIButton>();
    if (button.FunctionCount == 0) { answer |= 1; }

    button.AddFunction(UIFunctionLanguage.Lua, "begin_game");
    button.AddFunction(UIFunctionLanguage.CSharp, "Menu.Begin");
    string first = button.FunctionAt(0, out UIFunctionLanguage first_language);
    string second = button.FunctionAt(1, out UIFunctionLanguage second_language);
    if (button.FunctionCount == 2 && first == "begin_game" && first_language == UIFunctionLanguage.Lua && second == "Menu.Begin" && second_language == UIFunctionLanguage.CSharp) { answer |= 2; }

    button.RemoveFunctionAt(0);
    if (button.FunctionCount == 1 && button.FunctionAt(0, out UIFunctionLanguage left) == "Menu.Begin" && left == UIFunctionLanguage.CSharp) { answer |= 4; }
    button.RemoveFunctionAt(7);
    if (button.FunctionCount == 1 && button.FunctionAt(7, out _) == "") { answer |= 8; }
    return answer;
  }
}
