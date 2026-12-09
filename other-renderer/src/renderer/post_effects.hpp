/**
 * \file renderer/post_effects.hpp
 * how a scene's lit picture is finished: its exposure and tone curve, bloom, colour
 * grading, vignette and grain. a scene says them (the Post Effects component); this is
 * what a frame carries of them and what the shaders are told
 **/
#ifndef OTHER_RENDERER_RENDERER_POST_EFFECTS_HPP
#define OTHER_RENDERER_RENDERER_POST_EFFECTS_HPP

#include <cstdint>

#include <glm/glm.hpp>

namespace other {

  /// how the brightest of the lit picture is brought down into what a screen can show
  enum class tone_curve : uint8_t {
    ACES,
    REINHARD,
    /// none: what is brighter than the screen's white is cut off at it
    NONE,
  };

  /// the levels of the bloom's picture, each half the one before: the default pipeline's
  ///  file gives its texture as many
  constexpr uint32_t kBloomLevels = 6;

  struct post_settings {
    /// the scene says them. without that the exposure is the pipeline's file's, and the
    ///  rest is as it stands here, which is nothing
    bool from_scene = false;
    float exposure = 0.6f;
    tone_curve curve = tone_curve::ACES;
    /// how strong the glow about what is bright is. 0: none, and its passes are not run
    float bloom = 0.f;
    /// how bright a place is before it glows, in the lit picture's own numbers
    float bloom_threshold = 1.f;
    /// 0 keeps the glow close about what makes it, 1 spreads it wide
    float bloom_spread = 0.5f;
    float contrast = 1.f;
    float saturation = 1.f;
    /// what the picture's light is multiplied by, before the tone curve
    glm::vec3 color_filter{ 1.f };
    /// under 0 cooler (bluer), over 0 warmer, to 1 either way
    float temperature = 0.f;
    /// how dark the picture's corners are drawn, and how far from its middle that begins
    float vignette = 0.f;
    float vignette_size = 0.5f;
    float grain = 0.f;
  };

  /// what the shaders are given of them, for one view
  struct post_uniforms {
    /// strength, threshold, spread, levels
    glm::vec4 bloom{ 0.f, 1.f, 0.5f, static_cast<float>(kBloomLevels) };
    /// contrast, saturation, the tone curve's number
    glm::vec4 grade{ 1.f, 1.f, 0.f, 0.f };
    /// the filter with the temperature in it
    glm::vec4 filter{ 1.f };
    /// the vignette's strength and size, the grain's strength and a number that is
    ///  another every frame
    glm::vec4 finish{ 0.f, 0.5f, 0.f, 0.f };
  };

  /// what the light is multiplied by for a temperature: 1 at 0, bluer under, redder over
  glm::vec3 temperature_tint(float temperature);
  /// whether the bloom's passes have anything to do in a view. a probe's view has none:
  ///  what a probe takes is the lit picture before any of this
  bool draws_bloom(const post_settings& post, bool probe_view);
  /// game_picture: the view is the game's own picture, which alone has the vignette and
  ///  the grain. frame: a count of frames, for the grain's pattern
  post_uniforms post_uniforms_of(const post_settings& post, bool game_picture, bool probe_view, uint32_t frame);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_POST_EFFECTS_HPP
