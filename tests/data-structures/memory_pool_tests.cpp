/**
 * \file data-structures/memory_pool_tests.cpp
 **/
#include "data-structures/memory_pool_tests.hpp"

namespace other {

  TEST_F(memory_pool_tests, move_constructor) {
    memory_pool<int, 10> pool1(true);
    auto [obj1, idx1] = pool1.emplace();
    obj1 = 42;

    memory_pool<int, 10> pool2(std::move(pool1));

    EXPECT_EQ(pool2.object_count(), 1);
    EXPECT_EQ(pool2[idx1], 42);
    EXPECT_EQ(pool1.object_count(), 0);
  }

  TEST_F(memory_pool_tests, free_runs_destructor_and_updates_counts) {
    pool_probe::reset();
    memory_pool<pool_probe, 4> pool;

    auto [obj, idx] = pool.emplace();
    ASSERT_EQ(pool_probe::constructed, 1);
    ASSERT_EQ(pool.size(), 1);
    ASSERT_FALSE(pool.empty());

    pool.free(idx);
    ASSERT_EQ(pool_probe::destroyed, 1);
    ASSERT_EQ(pool.size(), 0);
    ASSERT_TRUE(pool.empty());

    /// double free is a no-op, not an abort and not a second destruction
    pool.free(idx);
    ASSERT_EQ(pool_probe::destroyed, 1);
    ASSERT_EQ(pool.size(), 0);
  }

  TEST_F(memory_pool_tests, full_and_empty_track_live_objects) {
    memory_pool<int, 4> pool;
    std::array<size_t, 4> idxs{};

    for (size_t i = 0; i < 4; ++i) {
      auto [obj, idx] = pool.emplace();
      obj = static_cast<int>(i);
      idxs[i] = idx;
    }
    ASSERT_TRUE(pool.full());
    ASSERT_EQ(pool.size(), 4);
    ASSERT_EQ(pool.free_objects(), 0);

    pool.free(idxs[2]);
    ASSERT_FALSE(pool.full());
    ASSERT_EQ(pool.size(), 3);
    ASSERT_EQ(pool.free_objects(), 1);

    for (size_t i = 0; i < 4; ++i) {
      if (i != 2) {
        pool.free(idxs[i]);
      }
    }
    ASSERT_TRUE(pool.empty());
    ASSERT_EQ(pool.free_objects(), 4);
  }

  TEST_F(memory_pool_tests, churn_beyond_lifetime_capacity) {
    memory_pool<int, 4> pool;
    std::array<size_t, 4> idxs{};

    for (size_t i = 0; i < 4; ++i) {
      auto [obj, idx] = pool.emplace();
      idxs[i] = idx;
    }
    ASSERT_TRUE(pool.full());

    /// a pool must survive far more than Max lifetime allocations as long as
    ///  the live count stays within capacity
    for (int32_t round = 0; round < 100; ++round) {
      pool.free(idxs[0]);
      ASSERT_FALSE(pool.full());
      ASSERT_EQ(pool.size(), 3);

      auto [obj, idx] = pool.emplace();
      ASSERT_EQ(idx, idxs[0]);
      ASSERT_TRUE(pool.full());
    }
    ASSERT_EQ(pool.size(), 4);
  }

  TEST_F(memory_pool_tests, clear_resets_pool) {
    pool_probe::reset();
    memory_pool<pool_probe, 4> pool;

    pool.emplace();
    pool.emplace();
    ASSERT_EQ(pool.size(), 2);

    pool.clear();
    ASSERT_TRUE(pool.empty());
    ASSERT_FALSE(pool.full());
    ASSERT_EQ(pool_probe::destroyed, 2);

    auto [obj, idx] = pool.emplace();
    ASSERT_EQ(idx, 0);
    ASSERT_EQ(pool.size(), 1);
  }

  TEST_F(memory_pool_tests, freed_slots_are_given_again_oldest_first_and_never_one_in_use) {
    memory_pool<int, 4> pool;
    for (size_t i = 0; i < 4; ++i) {
      pool.emplace();
    }

    /// every slot has been used once: what is freed comes back in the order it was freed
    pool.free(2);
    pool.free(0);
    pool.free(3);
    EXPECT_EQ(pool.emplace().second, 2u);
    EXPECT_EQ(pool.emplace().second, 0u);
    pool.free(1);
    EXPECT_EQ(pool.emplace().second, 3u);
    EXPECT_EQ(pool.emplace().second, 1u);
    EXPECT_TRUE(pool.full());

    /// many times round the ring, a slot is one object's at a time
    std::array<int, 4> held = {};
    for (size_t i = 0; i < 4; ++i) {
      held[i] = 100 + static_cast<int>(i);
      pool[i] = held[i];
    }
    for (int round = 1; round <= 50; ++round) {
      const size_t later = static_cast<size_t>(round) % 4;
      const size_t sooner = static_cast<size_t>(round + 3) % 4;
      pool.free(sooner);
      pool.free(later);
      auto [one, one_idx] = pool.emplace();
      ASSERT_EQ(one_idx, sooner);
      auto [two, two_idx] = pool.emplace();
      ASSERT_EQ(two_idx, later);
      one = round;
      two = -round;
      held[sooner] = round;
      held[later] = -round;
      for (size_t i = 0; i < 4; ++i) {
        ASSERT_EQ(pool[i], held[i]) << "slot " << i << " in round " << round;
      }
    }

    /// a slot freed before all have been used once waits until they have
    memory_pool<int, 4> fresh;
    fresh.emplace();
    fresh.emplace();
    fresh.free(0);
    EXPECT_EQ(fresh.emplace().second, 2u);
    EXPECT_EQ(fresh.emplace().second, 3u);
    EXPECT_EQ(fresh.emplace().second, 0u);
    EXPECT_TRUE(fresh.full());
  }

}  // namespace other
