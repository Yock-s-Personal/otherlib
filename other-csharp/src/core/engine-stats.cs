using System;
using OtherCsBindings;

namespace Other.Core
{
  /// what a number of EngineStats is
  /// \note engine_stats::kind natively is the same list in the same order
  public enum EngineStatKind
  {
    /// milliseconds of the average frame
    Time,
    /// how many in the average frame
    Count,
    /// as it stood when the numbers were last made
    Value,
  }

  /// the numbers the engine keeps of its own work, by name: where a frame's time goes
  ///  ("system.scene", "draw.view.game"), what is counted in a frame ("draw.calls") and
  ///  what stands at some size ("physics.bodies"). they are made again about twice a
  ///  second (Revision), so they can be read as they stand. a name has a place, which it
  ///  keeps; there are more names as the engine comes to more of its work
  public static unsafe class EngineStats
  {
    [NativeFunction("EngineStatsCount")]
    internal static delegate* unmanaged[Cdecl]<int> NativeCount;
    [NativeFunction("EngineStatsName")]
    internal static delegate* unmanaged[Cdecl]<int, byte*> NativeName;
    [NativeFunction("EngineStatsKind")]
    internal static delegate* unmanaged[Cdecl]<int, int> NativeKind;
    [NativeFunction("EngineStatsValue")]
    internal static delegate* unmanaged[Cdecl]<int, double> NativeValue;
    [NativeFunction("EngineStatsFind")]
    internal static delegate* unmanaged[Cdecl]<byte*, int> NativeFind;
    [NativeFunction("EngineStatsRevision")]
    internal static delegate* unmanaged[Cdecl]<ulong> NativeRevision;
    [NativeFunction("PhysicsWriteProfileChart")]
    internal static delegate* unmanaged[Cdecl]<NativeBool32> NativeWritePhysicsChart;

    /// how many numbers there are. places run from 0 to one less
    public static int Count => NativeCount();
    /// another number each time they are made again
    public static ulong Revision => NativeRevision();

    public static string NameAt(int place)
    {
      return Utf8Arg.Read(NativeName(place));
    }

    public static EngineStatKind KindAt(int place)
    {
      return (EngineStatKind)NativeKind(place);
    }

    /// a Time in milliseconds of the average frame, a Count in the average frame, a Value
    ///  as it stood. 0 for a place there is none at
    public static double ValueAt(int place)
    {
      return NativeValue(place);
    }

    /// the place of the number of that name; -1 when there is none yet
    public static int Find(string name)
    {
      using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
      return NativeFind(name_utf8.Pointer);
    }

    /// the file Jolt's own profiler writes into the working folder when asked
    public const string kPhysicsChartFile = "profile_chart_jolt.html";

    /// Jolt's own profiler is asked for its chart of the next physics step, which it
    ///  writes when that step is over. false when it is off: it is on when the config
    ///  the engine was started with has physics.jolt-profiler set. its sections are
    ///  among the numbers too, a time under "jolt.<section>" with what the section
    ///  called in it, over all of Jolt's threads, and how many under "jolt-calls.<section>"
    public static bool WritePhysicsChart()
    {
      return NativeWritePhysicsChart();
    }

    /// the number of that name; 0 when there is none yet
    public static double Value(string name)
    {
      int place = Find(name);
      return place < 0 ? 0.0 : NativeValue(place);
    }
  }
}
