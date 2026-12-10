using System.IO;

using Other;
using Other.Core;

/// asks for a picture of the screen now and then, so the arena reads the frame back and
///  writes a file while it is measured. the file is the machine's to throw away
public class StressCapture : SceneBehavior
{
  public float every = 15.0f;

  private float waited;

  protected override void OnUpdate()
  {
    waited += Time.UnscaledDeltaTime;
    if (waited < every || Screen.Capturing > 0)
    {
      return;
    }
    waited = 0.0f;
    Screen.Capture(Path.Combine(Path.GetTempPath(), "other-stress-capture.png"));
  }
}
