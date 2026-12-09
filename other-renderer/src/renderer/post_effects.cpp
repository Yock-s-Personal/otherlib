/**
 * \file renderer/post_effects.cpp
 **/
#include "renderer/post_effects.hpp"

#include <algorithm>

namespace other {

  glm::vec3 temperature_tint(const float temperature) {
    const float warm = std::clamp(temperature, -1.f, 1.f);
    /// red up and blue down by as much, and green a little the other way, so that white
    ///  stays about as bright as it was
    return { 1.f + 0.25f * warm, 1.f - 0.05f * warm, 1.f - 0.25f * warm };
  }

  bool draws_bloom(const post_settings& post, const bool probe_view) {
    return post.bloom > 0.f && !probe_view;
  }

  post_uniforms post_uniforms_of(const post_settings& post, const bool game_picture, const bool probe_view, const uint32_t frame) {
    post_uniforms made;
    made.bloom = {
      draws_bloom(post, probe_view) ? post.bloom : 0.f,
      std::max(post.bloom_threshold, 0.f),
      std::clamp(post.bloom_spread, 0.f, 1.f),
      static_cast<float>(kBloomLevels),
    };
    made.grade = { std::max(post.contrast, 0.f), std::max(post.saturation, 0.f), static_cast<float>(post.curve), 0.f };
    made.filter = glm::vec4(glm::max(post.color_filter, glm::vec3(0.f)) * temperature_tint(post.temperature), 1.f);
    const bool finished = game_picture && !probe_view;
    made.finish = {
      finished ? std::clamp(post.vignette, 0.f, 1.f) : 0.f,
      std::clamp(post.vignette_size, 0.f, 1.f),
      finished ? std::clamp(post.grain, 0.f, 1.f) : 0.f,
      /// under 1,024, so that it is a whole number in a float whatever the frame
      static_cast<float>(frame % 1024u),
    };
    return made;
  }

}  // namespace other
