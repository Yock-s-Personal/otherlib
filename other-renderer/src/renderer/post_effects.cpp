/**
 * \file renderer/post_effects.cpp
 **/
#include "renderer/post_effects.hpp"

#include <algorithm>
#include <cmath>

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

  bool meters_exposure(const post_settings& post, const bool probe_view) {
    return post.auto_exposure > 0.f && !probe_view;
  }

  float exposure_ease(const float seconds, const float speed) {
    if (seconds < 0.f || seconds >= 1.f) {
      return 1.f;
    }
    return 1.f - std::exp(-seconds * std::max(speed, 0.f));
  }

  void exposure_uniforms_of(post_uniforms& made, const post_settings& post, const bool probe_view, const uint32_t view, const float seconds) {
    if (!meters_exposure(post, probe_view)) {
      made.exposure = glm::vec4(0.f);
      return;
    }
    const float least = std::max(post.exposure_min, 1e-4f);
    made.exposure = {
      std::clamp(post.auto_exposure, 0.f, 1.f),
      static_cast<float>(std::min(view, kExposureViews - 1)),
      exposure_ease(seconds, post.exposure_speed),
      std::max(post.exposure, 1e-4f) * kExposureMean,
    };
    made.exposure_range = { least, std::max(post.exposure_max, least), 0.f, 0.f };
  }

  bool draws_motion(const post_settings& post, const bool game_picture, const bool probe_view) {
    return post.motion_blur > 0.f && game_picture && !probe_view;
  }

  bool keeps_motion(const post_settings& scene, const std::span<const post_volume> volumes) {
    /// the temporal anti-aliasing finds each pixel's place in the frame before by it
    const auto asks = [](const post_settings& post) -> bool {
      return post.motion_blur > 0.f || post.aliasing == anti_aliasing::TEMPORAL;
    };
    if (asks(scene)) {
      return true;
    }
    return std::ranges::any_of(volumes, [&asks](const post_volume& volume) -> bool { return volume.has_post && asks(volume.post); });
  }

  glm::vec4 motion_uniforms_of(const post_settings& post, const bool game_picture, const bool probe_view, const anti_aliasing drawn) {
    const bool blurred = draws_motion(post, game_picture, probe_view);
    if (!blurred && drawn != anti_aliasing::TEMPORAL) {
      return glm::vec4(0.f);
    }
    return { blurred ? std::clamp(post.motion_blur, 0.f, 1.f) : 0.f, kMotionMostBlur, 1.f, 0.f };
  }

  anti_aliasing aliasing_of(const post_settings& post, const bool game_picture, const bool probe_view) {
    if (probe_view) {
      return anti_aliasing::NONE;
    }
    if (post.aliasing == anti_aliasing::TEMPORAL && !game_picture) {
      return anti_aliasing::SMAA;
    }
    return post.aliasing;
  }

  glm::vec2 temporal_shift(const uint32_t frame) {
    /// the Halton numbers of 2 and 3: each new one falls in the widest gap left
    const auto part = [](uint32_t at, const uint32_t base) -> float {
      float sum = 0.f;
      float share = 1.f;
      while (at > 0) {
        share /= static_cast<float>(base);
        sum += share * static_cast<float>(at % base);
        at /= base;
      }
      return sum;
    };
    const uint32_t at = frame % kTemporalShifts + 1;
    return { part(at, 2) - 0.5f, part(at, 3) - 0.5f };
  }

  glm::vec4 aliasing_uniforms_of(const anti_aliasing drawn, const bool kept, const glm::vec2& shift, const glm::ivec2& size) {
    if (drawn != anti_aliasing::TEMPORAL || size.x <= 0 || size.y <= 0) {
      return { static_cast<float>(drawn), 0.f, 0.f, 0.f };
    }
    return { static_cast<float>(drawn), kept ? kTemporalKept : 0.f, shift.x / static_cast<float>(size.x), shift.y / static_cast<float>(size.y) };
  }

  float motion_spread(const glm::vec4& motion, const float pixels) {
    /// the shutter is open about the middle of the frame: half the way to each side
    return std::min(std::max(pixels, 0.f) * motion.x * 0.5f, motion.y);
  }

  bool draws_focus(const float defocus_angle, const bool probe_view) {
    return defocus_angle > 0.f && !probe_view;
  }

  glm::vec4 focus_uniforms_of(const float defocus_angle, const float focus_dist, const float fov, const bool probe_view) {
    if (!draws_focus(defocus_angle, probe_view)) {
      return glm::vec4(0.f);
    }
    /// the lens is as wide as the angle makes it at the focus distance, and a thing
    ///  endlessly far is spread over as much of the picture as the lens is of the view
    ///  there: half the angle's tangent over half the field of view's, of half the height
    const float lens = std::tan(glm::radians(std::min(defocus_angle, 90.f)) * 0.5f);
    const float view = std::tan(glm::radians(std::clamp(fov, 1.f, 179.f)) * 0.5f);
    return { std::max(focus_dist, 1e-3f), 0.5f * lens / view, kFocusMostSpread, 0.f };
  }

  float focus_spread(const glm::vec4& focus, const float distance) {
    const float far_off = std::max(distance, 1e-3f);
    return std::min(std::abs(far_off - focus.x) / far_off * focus.y, focus.z);
  }

  float volume_weight(const post_volume& volume, const glm::vec3& eye) {
    const glm::vec3 inside = volume.half_size - glm::abs(eye - volume.place);
    const float nearest = std::min({ inside.x, inside.y, inside.z });
    if (nearest <= 0.f) {
      return 0.f;
    }
    const float weight = std::clamp(volume.weight, 0.f, 1.f);
    return volume.fade > 0.f ? weight * std::min(nearest / volume.fade, 1.f) : weight;
  }

  post_settings post_at(const post_settings& scene, const std::span<const post_volume> volumes, const glm::vec3& eye) {
    post_settings mixed = scene;
    for (const post_volume& volume : volumes) {
      const float by = volume.has_post ? volume_weight(volume, eye) : 0.f;
      if (by <= 0.f) {
        continue;
      }
      const post_settings& to = volume.post;
      mixed.from_scene = true;
      mixed.exposure = glm::mix(mixed.exposure, to.exposure, by);
      /// a curve is one or another: it changes over half way in
      mixed.curve = by >= 0.5f ? to.curve : mixed.curve;
      mixed.bloom = glm::mix(mixed.bloom, to.bloom, by);
      mixed.bloom_threshold = glm::mix(mixed.bloom_threshold, to.bloom_threshold, by);
      mixed.bloom_spread = glm::mix(mixed.bloom_spread, to.bloom_spread, by);
      mixed.contrast = glm::mix(mixed.contrast, to.contrast, by);
      mixed.saturation = glm::mix(mixed.saturation, to.saturation, by);
      mixed.color_filter = glm::mix(mixed.color_filter, to.color_filter, by);
      mixed.temperature = glm::mix(mixed.temperature, to.temperature, by);
      mixed.vignette = glm::mix(mixed.vignette, to.vignette, by);
      mixed.vignette_size = glm::mix(mixed.vignette_size, to.vignette_size, by);
      mixed.grain = glm::mix(mixed.grain, to.grain, by);
      mixed.auto_exposure = glm::mix(mixed.auto_exposure, to.auto_exposure, by);
      mixed.exposure_min = glm::mix(mixed.exposure_min, to.exposure_min, by);
      mixed.exposure_max = glm::mix(mixed.exposure_max, to.exposure_max, by);
      mixed.exposure_speed = glm::mix(mixed.exposure_speed, to.exposure_speed, by);
      mixed.motion_blur = glm::mix(mixed.motion_blur, to.motion_blur, by);
      mixed.aliasing = by >= 0.5f ? to.aliasing : mixed.aliasing;
    }
    return mixed;
  }

  fog_settings fog_at(const fog_settings& scene, const std::span<const post_volume> volumes, const glm::vec3& eye) {
    fog_settings mixed = scene;
    for (const post_volume& volume : volumes) {
      const float by = volume.has_fog ? volume_weight(volume, eye) : 0.f;
      if (by <= 0.f) {
        continue;
      }
      fog_settings to = volume.fog;
      if (mixed.density <= 0.f) {
        mixed = to;
        mixed.density = 0.f;
      } else if (to.density <= 0.f) {
        to = mixed;
        to.density = 0.f;
      }
      mixed.color = glm::mix(mixed.color, to.color, by);
      mixed.density = glm::mix(mixed.density, to.density, by);
      mixed.start = glm::mix(mixed.start, to.start, by);
      mixed.height = glm::mix(mixed.height, to.height, by);
      mixed.height_falloff = glm::mix(mixed.height_falloff, to.height_falloff, by);
      mixed.max_cover = glm::mix(mixed.max_cover, to.max_cover, by);
      mixed.sky = glm::mix(mixed.sky, to.sky, by);
    }
    return mixed;
  }

  fog_uniforms fog_uniforms_of(const fog_settings& fog) {
    return {
      .color = glm::vec4(glm::max(fog.color, glm::vec3(0.f)), std::clamp(fog.max_cover, 0.f, 1.f)),
      .shape = { std::max(fog.density, 0.f), std::max(fog.start, 0.f), std::max(fog.height_falloff, 0.f), fog.height },
      .more = { std::clamp(fog.sky, 0.f, 1.f), 0.f, 0.f, 0.f },
    };
  }

}  // namespace other
