using Other;
using Other.Core;

/// what a user's first script is: it turns its object, and says so once a second
public class Spin : SceneBehavior
{
  private float said;

  protected override void OnUpdate()
  {
    /// not a part of a quarter turn a second: a box a quarter turn on looks as it did
    Transform.EulerAngles += Vec3.Up * 37f * Time.DeltaTime;
    said += Time.DeltaTime;
    if (said >= 1f)
    {
      said = 0f;
      Logger.Log($"pack-test: the box is at {Transform.EulerAngles.Y:0} degrees");
    }
  }
}
