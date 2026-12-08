using Other;
using Other.Core;

/// writes how fast the arena is drawn into its object's text, twice a second: the frames
///  of that half second, so one slow frame does not flicker in it
public class StressFps : SceneBehavior
{
  public float every = 0.5f;

  private UIText text;
  private float waited;
  private int frames;

  protected override void OnStart()
  {
    text = GetComponent<UIText>();
  }

  protected override void OnUpdate()
  {
    /// the real length of a frame: the scene's own time slows and stops
    waited += Time.UnscaledDeltaTime;
    ++frames;
    if (text == null || waited < every)
    {
      return;
    }
    text.Text = $"{frames / waited:F1} fps ({1000.0f * waited / frames:F2} ms)";
    waited = 0.0f;
    frames = 0;
  }
}
