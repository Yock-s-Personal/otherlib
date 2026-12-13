/**
 * \file tests/scene/asset_hold_tests.cpp
 *
 * what a script loads and holds: counted by asset, let go as often as it was taken, kept
 * while a component has it, dropped with the play that took it, and never of another kind
 * than was asked for
 **/
#include "asset_hold_tests.hpp"

#include <gtest/gtest.h>

#include "memory/arena.hpp"
#include "serialization/component_codec.hpp"

#include "object/animation_component.hpp"
#include "scene/scene.hpp"

namespace other {

  TEST_F(asset_hold_tests, a_hold_taken_twice_is_let_go_twice) {
    asset_rig rig;
    const filepath walk = rig.clip("walk");

    const natural_t held = rig.handler->hold_asset(walk, asset::ANIMATION);
    ASSERT_NE(held, 0u);
    EXPECT_EQ(rig.handler->get_asset_state(held), asset_state::LOADING);
    EXPECT_EQ(rig.handler->hold_asset(walk, asset::ANIMATION), held);
    EXPECT_EQ(rig.handler->holds_on(held), 2u);
    ASSERT_TRUE(rig.loaded(held));

    EXPECT_TRUE(rig.handler->release_hold(held));
    EXPECT_EQ(rig.handler->holds_on(held), 1u);
    rig.step();
    EXPECT_TRUE(rig.handler->asset_loaded(held));

    EXPECT_TRUE(rig.handler->release_hold(held));
    EXPECT_EQ(rig.handler->holds_on(held), 0u);
    ASSERT_TRUE(rig.unloaded(held));
    EXPECT_EQ(rig.handler->get_asset_state(held), asset_state::UNLOADED);
    /// there is nothing left to let go
    EXPECT_FALSE(rig.handler->release_hold(held));
    EXPECT_FALSE(rig.handler->release_hold(987654u));
  }

  TEST_F(asset_hold_tests, let_go_while_it_loads_it_is_unloaded_when_the_load_settles) {
    asset_rig rig;
    const natural_t held = rig.handler->hold_asset(rig.clip("walk"), asset::ANIMATION);
    ASSERT_NE(held, 0u);
    ASSERT_TRUE(rig.handler->asset_loading(held));
    EXPECT_TRUE(rig.handler->release_hold(held));
    ASSERT_TRUE(rig.pump([&]() -> bool { return rig.handler->get_asset_state(held) == asset_state::UNLOADED; }));
    EXPECT_FALSE(rig.handler->asset_loaded(held));
  }

  TEST_F(asset_hold_tests, what_was_let_go_stays_while_a_component_has_it) {
    asset_rig rig;
    scene s{ "Hold Scene" };
    scene_object& walker = s.create_object("Walker");
    s.add_component<animation_component>(&walker);
    rig.handler->set_named_check([&s](natural_t asset_id) -> bool { return serialization::scene_names_asset(s, asset_id); });

    const natural_t held = rig.handler->hold_asset(rig.clip("walk"), asset::ANIMATION);
    ASSERT_TRUE(rig.loaded(held));
    EXPECT_FALSE(serialization::scene_names_asset(s, held));
    s.get_component<animation_component>(&walker)->animation_asset_id = held;
    EXPECT_TRUE(serialization::scene_names_asset(s, held));

    EXPECT_TRUE(rig.handler->release_hold(held));
    EXPECT_TRUE(rig.handler->has_released());
    rig.handler->sweep_released();
    rig.step();
    EXPECT_TRUE(rig.handler->asset_loaded(held)) << "the walker still has the clip";

    /// held again while it waited: it is the new hold's to end, as it was the first one's
    EXPECT_EQ(rig.handler->hold_asset(rig.folder / "walk.oanim", asset::ANIMATION), held);
    EXPECT_FALSE(rig.handler->has_released());
    EXPECT_TRUE(rig.handler->release_hold(held));
    EXPECT_TRUE(rig.handler->asset_loaded(held));

    s.get_component<animation_component>(&walker)->animation_asset_id = 0;
    rig.handler->sweep_released();
    EXPECT_FALSE(rig.handler->has_released());
    ASSERT_TRUE(rig.unloaded(held));
    EXPECT_EQ(rig.handler->get_asset_state(held), asset_state::UNLOADED);
  }

  TEST_F(asset_hold_tests, a_file_of_another_kind_is_refused_with_both_kinds) {
    asset_rig rig;
    const filepath walk = rig.clip("walk");

    std::string why;
    EXPECT_EQ(rig.handler->hold_asset(walk, asset::TEXTURE, &why), 0u);
    EXPECT_NE(why.find("an animation"), std::string::npos) << why;
    EXPECT_NE(why.find("a texture"), std::string::npos) << why;
    EXPECT_EQ(rig.handler->get_num_assets_in_flight(), 0u) << "nothing was loaded to find that out";

    why.clear();
    EXPECT_EQ(rig.handler->hold_asset(rig.material("hull", 0.35f), asset::MODEL_SOURCE, &why), 0u);
    EXPECT_NE(why.find("a material"), std::string::npos) << why;
    EXPECT_NE(why.find("a model"), std::string::npos) << why;

    why.clear();
    EXPECT_EQ(rig.handler->hold_asset(rig.folder / "nothing.oanim", asset::ANIMATION, &why), 0u);
    EXPECT_NE(why.find("there is no file"), std::string::npos) << why;
  }

  TEST_F(asset_hold_tests, holds_a_play_left_are_dropped_when_it_stops) {
    asset_rig rig;
    const filepath walk = rig.clip("walk");
    const filepath run = rig.clip("run");

    /// one taken before the play is not the play's
    const natural_t before = rig.handler->hold_asset(walk, asset::ANIMATION);
    rig.handler->begin_play_holds();
    EXPECT_EQ(rig.handler->hold_asset(walk, asset::ANIMATION), before);
    const natural_t during = rig.handler->hold_asset(run, asset::ANIMATION);
    EXPECT_EQ(rig.handler->hold_asset(run, asset::ANIMATION), during);
    /// and one of the play's that its script let go itself is not left
    EXPECT_TRUE(rig.handler->release_hold(during));
    ASSERT_TRUE(rig.loaded(before));
    ASSERT_TRUE(rig.loaded(during));

    const ostd::vector<natural_t> left = rig.handler->drop_play_holds();
    EXPECT_EQ(left.size(), 2u);
    EXPECT_EQ(rig.handler->holds_on(before), 1u);
    EXPECT_EQ(rig.handler->holds_on(during), 0u);
    ASSERT_TRUE(rig.unloaded(during));
    EXPECT_TRUE(rig.handler->asset_loaded(before));

    /// nothing is the play's once it has stopped
    EXPECT_TRUE(rig.handler->drop_play_holds().empty());
    EXPECT_EQ(rig.handler->hold_asset(walk, asset::ANIMATION), before);
    EXPECT_TRUE(rig.handler->drop_play_holds().empty());
    EXPECT_EQ(rig.handler->holds_on(before), 2u);
  }

  TEST_F(asset_hold_tests, a_hold_that_is_no_scripts_outlives_the_play_it_was_taken_in) {
    asset_rig rig;
    const filepath walk = rig.clip("walk");

    /// as a model holds its textures: the model is loaded while the scene plays, and stays
    rig.handler->begin_play_holds();
    const natural_t held = rig.handler->hold_asset(walk, asset::ANIMATION, nullptr, /*by_script=*/false);
    ASSERT_NE(held, 0u);
    EXPECT_EQ(rig.handler->hold_asset(walk, asset::ANIMATION), held);
    EXPECT_EQ(rig.handler->hold_asset(walk, asset::ANIMATION), held);
    ASSERT_TRUE(rig.loaded(held));

    /// one the script lets go itself is not the other's, and the stop takes the script's last
    EXPECT_TRUE(rig.handler->release_hold(held));
    EXPECT_EQ(rig.handler->drop_play_holds().size(), 1u);
    EXPECT_EQ(rig.handler->holds_on(held), 1u);
    EXPECT_TRUE(rig.handler->drop_play_holds().empty());
    rig.step();
    EXPECT_TRUE(rig.handler->asset_loaded(held));
    /// a script has none of its own left to let go
    EXPECT_FALSE(rig.handler->release_hold(held));

    /// it goes when what took it lets it go, and that is let go once
    EXPECT_TRUE(rig.handler->release_hold(held, /*by_script=*/false));
    EXPECT_FALSE(rig.handler->release_hold(held, /*by_script=*/false));
    ASSERT_TRUE(rig.unloaded(held));
  }

  TEST_F(asset_hold_tests, an_asset_loaded_before_it_was_held_is_left_loaded) {
    asset_rig rig;
    const filepath walk = rig.clip("walk");
    const natural_t loaded = rig.handler->load_asset(walk);
    ASSERT_TRUE(rig.loaded(loaded));

    EXPECT_EQ(rig.handler->hold_asset(walk, asset::ANIMATION), loaded);
    EXPECT_TRUE(rig.handler->release_hold(loaded));
    EXPECT_FALSE(rig.handler->has_released());
    rig.step();
    EXPECT_TRUE(rig.handler->asset_loaded(loaded)) << "whatever loaded it has not unloaded it";
  }

  TEST_F(asset_hold_tests, a_load_that_ends_is_told_with_its_asset) {
    asset_rig rig;
    ostd::vector<natural_t> loaded;
    ostd::vector<natural_t> failed;
    rig.events.add_listener(kAssetLoadedEvent, [&loaded](const value& data) {
      const natural_t& id = data;
      loaded.push_back(id);
    });
    rig.events.add_listener(kAssetLoadFailedEvent, [&failed](const value& data) {
      const natural_t& id = data;
      failed.push_back(id);
    });

    const natural_t good = rig.handler->hold_asset(rig.clip("walk"), asset::ANIMATION);
    const natural_t bad = rig.handler->hold_asset(rig.broken_clip("limp"), asset::ANIMATION);
    ASSERT_NE(good, 0u);
    ASSERT_NE(bad, 0u);
    ASSERT_TRUE(rig.pump([&]() -> bool { return !loaded.empty() && !failed.empty(); }));
    EXPECT_EQ(loaded, ostd::vector<natural_t>{ good });
    EXPECT_EQ(failed, ostd::vector<natural_t>{ bad });
    EXPECT_EQ(rig.handler->get_asset_state(good), asset_state::LOADED);
    EXPECT_EQ(rig.handler->get_asset_state(bad), asset_state::ERROR_STATE);

    /// an unload is not a load that ended
    EXPECT_TRUE(rig.handler->release_hold(good));
    ASSERT_TRUE(rig.unloaded(good));
    rig.step();
    EXPECT_EQ(loaded.size(), 1u);
  }

  TEST_F(asset_hold_tests, a_file_held_and_let_go_many_times_leaves_nothing_but_its_ids) {
    asset_rig rig;
    const filepath walk = rig.clip("walk");
    arena* memory = subsystem<arena>::get();

    /// each time round is a new asset with a new id: what an unloaded one leaves behind
    ///  is there once for each
    constexpr uint32_t kSettling = 8;
    constexpr uint32_t kRounds = 72;
    size_t settled = 0;
    natural_t first = 0;
    natural_t last = 0;
    for (uint32_t round = 0; round < kRounds; ++round) {
      last = rig.handler->hold_asset(walk, asset::ANIMATION);
      ASSERT_NE(last, 0u);
      ASSERT_TRUE(rig.loaded(last));
      ASSERT_TRUE(rig.handler->release_hold(last));
      ASSERT_TRUE(rig.unloaded(last));
      if (round == 0) {
        first = last;
      }
      if (round + 1 == kSettling) {
        settled = memory->get_stats().live_allocations;
      }
    }
    ASSERT_NE(last, first);
    EXPECT_LE(memory->get_stats().live_allocations, settled + 8);

    /// and the first of them is still known for what it is
    EXPECT_TRUE(rig.handler->asset_exists(first));
    EXPECT_EQ(rig.handler->get_asset_state(first), asset_state::UNLOADED);
    EXPECT_EQ(rig.handler->get_asset_state(last + 1000), asset_state::ERROR_STATE);
  }

}  // namespace other
