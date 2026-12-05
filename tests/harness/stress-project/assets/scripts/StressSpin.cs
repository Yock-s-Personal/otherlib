using Other;
using Other.Core;

/// turns its object and lifts it up and down: a little work every frame, in C#
public class StressSpin : SceneBehavior
{
  public float turn_speed = 90.0f;
  public float rise = 0.5f;

  private Vec3 home;
  private float clock;

  protected override void OnStart()
  {
    home = Transform.Position;
  }

  protected override void OnUpdate()
  {
    clock += Time.DeltaTime;
    Transform.EulerAngles += Vec3.Up * turn_speed * Time.DeltaTime;
    Transform.Position = home + Vec3.Up * (Mathf.Sin(clock * 2.0f) * rise);
  }
}
