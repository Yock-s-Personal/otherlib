/**
 * \file scene/object_tags.cpp
 **/
#include "scene/object_tags.hpp"

#include <algorithm>

#include "object/camera_component.hpp"
#include "object/light_component.hpp"
#include "scene/scene.hpp"

namespace other {
  namespace object_tags {

    namespace {

      /// built the first time it is asked for: a container with static storage would be
      ///  built before the arena is there
      ostd::vector<tag_rule>& all_rules() {
        static ostd::vector<tag_rule> held = {
          tag_rule{
            .name = std::string{ kMainCamera },
            .says = "The camera the scene is seen through.",
            .needs = "a camera",
            .fits = +[](const scene& in, natural_t object) -> bool { return in.has_component<camera_component>(object); },
            .most = 1,
            .given = true,
          },
          tag_rule{
            .name = std::string{ kSun },
            .says = "The directional light that lights through the sky and casts the shadow.",
            .needs = "a directional light",
            .fits = +[](const scene& in, natural_t object) -> bool { return in.has_component<direction_light_component>(object); },
            .most = 1,
            .given = false,
          },
        };
        return held;
      }

    }  // namespace

    bool is_name(const std::string_view text) {
      if (text.empty() || text.size() > kLongestName || text.front() == ' ' || text.back() == ' ') {
        return false;
      }
      /// one line, and nothing that is not to be seen
      return std::ranges::none_of(text, [](char c) -> bool { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; });
    }

    const ostd::vector<tag_rule>& rules() {
      return all_rules();
    }

    const tag_rule* rule_of(const std::string_view tag) {
      const ostd::vector<tag_rule>& held = all_rules();
      const auto found = std::ranges::find_if(held, [tag](const tag_rule& rule) -> bool { return rule.name == tag; });
      return found != held.end() ? &*found : nullptr;
    }

    void set_rule(tag_rule rule) {
      OTHER_ASSERT(is_name(rule.name), "'{}' is nothing a tag can be, and cannot have a rule.", rule.name);
      ostd::vector<tag_rule>& held = all_rules();
      const auto found = std::ranges::find_if(held, [&rule](const tag_rule& has) -> bool { return has.name == rule.name; });
      if (found != held.end()) {
        *found = std::move(rule);
      } else {
        held.push_back(std::move(rule));
      }
    }

  }  // namespace object_tags
}  // namespace other
