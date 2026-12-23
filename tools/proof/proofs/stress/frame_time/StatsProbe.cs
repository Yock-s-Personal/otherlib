using System;
using System.Globalization;
using System.IO;
using System.Text;

using Other;
using Other.Core;

/// writes the engine's numbers to a file every two seconds, a line a time. the proof
///  puts it in its copy of the stress project; the file is named by the proof
public class StatsProbe : SceneBehavior
{
  private float waited;
  private float passed;
  private string file = "";

  protected override void OnStart()
  {
    file = Environment.GetEnvironmentVariable("OTHER_PROOF_STATS_OUT") ?? "";
  }

  protected override void OnUpdate()
  {
    waited += Time.UnscaledDeltaTime;
    passed += Time.UnscaledDeltaTime;
    if (waited < 2.0f || file.Length == 0)
    {
      return;
    }
    waited = 0.0f;
    var line = new StringBuilder();
    line.Append("{\"t\":").Append(passed.ToString("F2", CultureInfo.InvariantCulture));
    int count = EngineStats.Count;
    for (int i = 0; i < count; ++i)
    {
      string name = EngineStats.NameAt(i);
      if (!(name.StartsWith("physics.") || name.StartsWith("scene.") || name.StartsWith("frame") || name.StartsWith("draw.")))
      {
        continue;
      }
      line.Append(",\"").Append(name.Replace("\\", "/").Replace("\"", "'")).Append("\":").Append(EngineStats.ValueAt(i).ToString("R", CultureInfo.InvariantCulture));
    }
    line.Append("}\n");
    File.AppendAllText(file, line.ToString());
  }
}
