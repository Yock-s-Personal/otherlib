using System;

namespace Other
{
  /// numbers that only look random, and are the same again from the same seed. it is
  ///  seeded_random of the engine (other-core/src/math/seeded_random.hpp) written again:
  ///  the two give the same numbers, and Lua and a program draw theirs from the engine's
  public sealed class Random
  {
    private const ulong kMultiplier = 6364136223846793005ul;
    private const ulong kStream = 1442695040888963407ul;

    private ulong state;

    /// one for whoever wants a number and has no seed of their own to keep. it begins
    ///  from the clock, so a game that sets no seed is not the same every run
    public static Random Shared { get; } = new Random(unchecked((ulong)Environment.TickCount64));

    public Random(ulong seed = 0)
    {
      Seed(seed);
    }

    public void Seed(ulong seed)
    {
      state = 0;
      NextUInt();
      unchecked { state += seed; }
      NextUInt();
    }

    public uint NextUInt()
    {
      unchecked
      {
        ulong old = state;
        state = old * kMultiplier + kStream;
        uint mixed = (uint)(((old >> 18) ^ old) >> 27);
        int turn = (int)(old >> 59);
        return (mixed >> turn) | (mixed << ((32 - turn) & 31));
      }
    }

    /// from 0 up to and not 1
    public float Float() => (NextUInt() >> 8) * (1f / 16777216f);

    /// from min up to and not max
    public float Range(float min, float max) => min + (max - min) * Float();

    /// a whole number from min up to and not max. min when nothing is between them
    public long RangeInt(long min, long max)
    {
      if (max <= min)
      {
        return min;
      }
      unchecked
      {
        ulong span = Math.Min((ulong)max - (ulong)min, 0xFFFFFFFFul);
        return min + (long)(((ulong)NextUInt() * span) >> 32);
      }
    }

    public int RangeInt(int min, int max) => (int)RangeInt((long)min, (long)max);

    /// true that often: 0.25 is one time in four
    public bool Chance(float how_often) => Float() < how_often;
  }
}
