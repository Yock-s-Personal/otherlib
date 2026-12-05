/**
 * \file tests/scripting/type_choice_tests.cpp
 *
 * which type a name means when more than one script assembly has it: the rule, an
 * answer taken before the rule, and the answers the type cache keeps
 **/
#include <algorithm>
#include <utility>
#include <vector>

#include "bindings/native_script_types.hpp"
#include "dotnet/dotnet_assembly.hpp"
#include "dotnet/type_cache.hpp"

#include "gtest/gtest.h"
#include "script_environment_tests.hpp"

namespace other {
  namespace {

    constexpr std::string_view kBehavior = "TestBehavior";

    std::string_view chosen_assembly(const std::vector<type_candidate>& candidates, const std::string_view answer) {
      return candidates[choose_type(candidates, answer).chosen].assembly;
    }

  }  // namespace

  class type_choice_tests : public script_environment_tests {
   protected:
    void TearDown() override {
      /// an answer is the environment's until it is taken away, and the next test's too
      if (auto* env = subsystem<scripting_environment>::get(); env != nullptr) {
        env->set_script_type_choices({});
      }
      script_environment_tests::TearDown();
    }

    type_cache& types() {
      return *subsystem<scripting_environment>::get()->get_dotnet_host().get_type_cache();
    }
  };

  TEST_F(type_choice_tests, behaviors_are_a_listed_kind) {
    const std::span<const script_type_kind> kinds = script_type_kinds();
    ASSERT_FALSE(kinds.empty());
    EXPECT_TRUE(std::ranges::any_of(kinds, [](const script_type_kind& kind) -> bool {
      return kind.name == "behavior" && kind.base_type == "Other.Core.OtherBehavior";
    }));
  }

  TEST_F(type_choice_tests, the_rule_takes_a_project_assembly_over_a_driver_module) {
    const std::vector<type_candidate> candidates = {
      { .assembly = "Aardvark", .driver_module = true, .id = 1 },
      { .assembly = "Game", .driver_module = false, .id = 2 },
    };
    const type_choice choice = choose_type(candidates, "");
    EXPECT_EQ(choice.chosen, 1u);
    EXPECT_FALSE(choice.by_answer);
  }

  TEST_F(type_choice_tests, the_rule_takes_the_lower_assembly_name_whatever_the_order) {
    std::vector<type_candidate> candidates = {
      { .assembly = "Zebra", .id = 1 },
      { .assembly = "Game", .id = 2 },
      { .assembly = "Mods", .id = 3 },
    };
    EXPECT_EQ(chosen_assembly(candidates, ""), "Game");
    std::ranges::reverse(candidates);
    EXPECT_EQ(chosen_assembly(candidates, ""), "Game");
  }

  TEST_F(type_choice_tests, an_answer_is_taken_before_the_rule) {
    const std::vector<type_candidate> candidates = {
      { .assembly = "Game", .driver_module = false, .id = 1 },
      { .assembly = "Tools", .driver_module = true, .id = 2 },
      { .assembly = "Zebra", .driver_module = false, .id = 3 },
    };
    for (const std::string_view answer : { "Game", "Tools", "Zebra" }) {
      const type_choice choice = choose_type(candidates, answer);
      EXPECT_TRUE(choice.by_answer) << answer;
      EXPECT_EQ(candidates[choice.chosen].assembly, answer);
    }
  }

  TEST_F(type_choice_tests, an_answer_that_names_no_candidate_leaves_the_rule) {
    const std::vector<type_candidate> candidates = {
      { .assembly = "Tools", .driver_module = true, .id = 1 },
      { .assembly = "Game", .driver_module = false, .id = 2 },
    };
    const type_choice choice = choose_type(candidates, "Gone");
    EXPECT_FALSE(choice.by_answer);
    EXPECT_EQ(candidates[choice.chosen].assembly, "Game");
  }

  TEST_F(type_choice_tests, one_candidate_is_chosen_with_or_without_an_answer) {
    const std::vector<type_candidate> candidates = { { .assembly = "Game", .id = 7 } };
    EXPECT_EQ(choose_type(candidates, "").chosen, 0u);
    EXPECT_FALSE(choose_type(candidates, "Gone").by_answer);
    EXPECT_TRUE(choose_type(candidates, "Game").by_answer);
  }

  TEST_F(type_choice_tests, an_answer_is_kept_and_taken_away_and_each_changes_the_stamp) {
    type_cache& cache = types();
    EXPECT_EQ(cache.choice_of("Game.Enemy"), "");

    uint64_t stamp = cache.stamp();
    cache.set_choice("Game.Enemy", "Game");
    EXPECT_EQ(cache.choice_of("Game.Enemy"), "Game");
    EXPECT_NE(cache.stamp(), stamp);

    /// the same answer again is no change
    stamp = cache.stamp();
    cache.set_choice("Game.Enemy", "Game");
    EXPECT_EQ(cache.stamp(), stamp);

    cache.set_choice("Game.Enemy", "Mods");
    EXPECT_EQ(cache.choice_of("Game.Enemy"), "Mods");
    EXPECT_NE(cache.stamp(), stamp);

    stamp = cache.stamp();
    cache.set_choice("Game.Enemy", "");
    EXPECT_EQ(cache.choice_of("Game.Enemy"), "");
    EXPECT_TRUE(cache.choices().empty());
    EXPECT_NE(cache.stamp(), stamp);

    /// and taking away what is not there is no change
    stamp = cache.stamp();
    cache.set_choice("Game.Enemy", "");
    EXPECT_EQ(cache.stamp(), stamp);
  }

  TEST_F(type_choice_tests, a_name_one_assembly_has_is_its_type_whatever_the_answer) {
    type_cache& cache = types();
    dotnet_type* by_rule = cache.get_type(kBehavior);
    ASSERT_NE(by_rule, nullptr);
    ASSERT_NE(by_rule->owner, nullptr);

    /// an answer for an assembly that is not loaded is kept and not used
    cache.set_choice(kBehavior, "NoSuchAssembly");
    EXPECT_EQ(cache.get_type(kBehavior), by_rule);
    EXPECT_EQ(cache.choice_of(kBehavior), "NoSuchAssembly");

    cache.set_choice(kBehavior, by_rule->owner->get_name());
    EXPECT_EQ(cache.get_type(kBehavior), by_rule);
  }

  TEST_F(type_choice_tests, no_name_is_shared_while_one_assembly_has_each) {
    auto* env = subsystem<scripting_environment>::get();
    ASSERT_NE(env, nullptr);
    type_cache& cache = types();
    ASSERT_NE(cache.get_type(kBehavior), nullptr);
    for (const shared_type_name& shared : cache.shared_names(&env->get_dotnet_host())) {
      EXPECT_NE(shared.name, kBehavior);
      EXPECT_GE(shared.assemblies.size(), 2u) << shared.name;
    }
  }

  TEST_F(type_choice_tests, the_environment_takes_a_whole_list_of_answers) {
    auto* env = subsystem<scripting_environment>::get();
    ASSERT_NE(env, nullptr);
    type_cache& cache = types();

    const std::vector<std::pair<std::string, std::string>> first = { { "Game.Enemy", "Game" }, { "Game.Door", "Mods" } };
    env->set_script_type_choices(first);
    EXPECT_EQ(cache.choice_of("Game.Enemy"), "Game");
    EXPECT_EQ(cache.choice_of("Game.Door"), "Mods");

    /// a name the next list does not have goes back to the rule
    const std::vector<std::pair<std::string, std::string>> second = { { "Game.Door", "Game" } };
    env->set_script_type_choices(second);
    EXPECT_EQ(cache.choice_of("Game.Enemy"), "");
    EXPECT_EQ(cache.choice_of("Game.Door"), "Game");
    EXPECT_EQ(cache.choices().size(), 1u);

    env->set_script_type_choices({});
    EXPECT_TRUE(cache.choices().empty());
  }

  TEST_F(type_choice_tests, choosing_the_assembly_a_behavior_is_already_from_leaves_it_as_it_is) {
    auto* env = subsystem<scripting_environment>::get();
    ASSERT_NE(env, nullptr);

    integer_t parent_id = -1;
    EXPECT_NO_FATAL_FAILURE(parent_id = env->create_object("TypeChoiceParent"));
    ASSERT_GE(parent_id, 0);
    EXPECT_NO_FATAL_FAILURE(env->attach_dotnet_object(parent_id, "TestParentObject"));
    EXPECT_NO_FATAL_FAILURE(env->attach_dotnet_behavior(parent_id, std::string{ kBehavior }));
    script_object* parent = env->get_object(parent_id);
    ASSERT_NE(parent, nullptr);
    ASSERT_EQ(parent->behavior_handles.size(), 1u);
    const auto* instance = parent->behavior_handles[0].instance;
    ASSERT_NE(instance, nullptr);

    const dotnet_type* type = types().get_type(kBehavior);
    ASSERT_NE(type, nullptr);
    ASSERT_NE(type->owner, nullptr);
    env->choose_script_type(kBehavior, type->owner->get_name());
    ASSERT_EQ(parent->behavior_handles.size(), 1u);
    EXPECT_EQ(parent->behavior_handles[0].instance, instance) << "a choice that changes no type made the behavior again";

    EXPECT_NO_FATAL_FAILURE(env->detach_all_dotnet_behaviors(parent_id));
    EXPECT_NO_FATAL_FAILURE(env->destroy_object(parent_id));
  }

  TEST_F(type_choice_tests, what_csharp_asks_is_what_the_type_cache_answers) {
    type_cache& cache = types();
    const dotnet_type* type = cache.get_type(kBehavior);
    ASSERT_NE(type, nullptr);

    int32_t id = 0;
    EXPECT_EQ(bindings::native_script_type_chosen("TestBehavior", &id), 1);
    EXPECT_EQ(id, type->dotnet_id);
    EXPECT_EQ(bindings::native_script_type_chosen("No.Such.Type", &id), 0);
    EXPECT_EQ(bindings::native_script_type_chosen(nullptr, &id), 0);
    EXPECT_EQ(bindings::native_script_type_stamp(), cache.stamp());
  }

}  // namespace other
