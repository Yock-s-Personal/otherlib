/**
 * \file renderer/post_effects.hpp
 * how a scene's lit picture is finished: its exposure and tone curve, bloom, colour
 * grading, vignette and grain. a scene says them (the Post Effects component); this is
 * what a frame carries of them and what the shaders are told. and the scene's fog, and
 * the boxes in which a camera has other values of either than the scene's. and a camera's
 * focus, and an exposure taken from the picture itself. and what moved in a frame
 * spread along its way. and how the finished picture's edges are smoothed
 **/
#ifndef OTHER_RENDERER_RENDERER_POST_EFFECTS_HPP
#define OTHER_RENDERER_RENDERER_POST_EFFECTS_HPP

#include <cstdint>
#include <span>

#include <glm/glm.hpp>

namespace other {

  /// how the brightest of the lit picture is brought down into what a screen can show
  enum class tone_curve : uint8_t {
    ACES,
    REINHARD,
    /// none: what is brighter than the screen's white is cut off at it
    NONE,
  };

  /// how the edges of the finished picture are smoothed
  enum class anti_aliasing : uint8_t {
    NONE,
    /// one pass: a blend along each edge found by its brightness
    FXAA,
    /// three passes: the edges' shapes found, and each blended by how much of a pixel it covers
    SMAA,
    /// each frame drawn shifted by a part of a pixel and mixed into the frames before
    TEMPORAL,
  };

  /// the levels of the bloom's picture, each half the one before: the default pipeline's
  ///  file gives its texture as many
  constexpr uint32_t kBloomLevels = 6;
  /// how many views keep an exposure of their own, taken from their own picture: the
  ///  default pipeline's file gives its texture as many places
  constexpr uint32_t kExposureViews = 16;
  /// the mean brightness of a picture that is drawn alike with the exposure taken from it
  ///  or not
  constexpr float kExposureMean = 0.3f;
  /// the most a thing out of focus is spread to each side, as a share of the picture's
  ///  height: what bounds the cost of it, and keeps a thing against the lens a thing
  constexpr float kFocusMostSpread = 0.016f;
  /// the most a moving thing is spread along its way to each side, in the picture's
  ///  pixels: two of the squares the fastest movement is kept in, which is as far as
  ///  the blur's pass looks for one
  constexpr float kMotionMostBlur = 32.f;
  /// how many seconds a view's camera matrix of the frame before stays that: a view not
  ///  drawn for longer has not moved
  constexpr float kMotionViewKept = 0.25f;
  /// how many shifts the temporal anti-aliasing goes through before they come round
  constexpr uint32_t kTemporalShifts = 8;
  /// the share of a pixel it takes from the picture kept of the frames before
  constexpr float kTemporalKept = 0.9f;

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
    /// how far the exposure goes from the one above toward the one the view's own
    ///  picture asks for. 0: not at all, and the picture is not measured
    float auto_exposure = 0.f;
    /// what the exposure taken from the picture is kept between
    float exposure_min = 0.1f;
    float exposure_max = 4.f;
    /// how fast it follows the picture: about how many times a second it closes most of
    ///  what is left
    float exposure_speed = 2.f;
    /// the share of a frame the camera's shutter is open: how much of what moved in the
    ///  frame is spread along its way. 0: none, and nothing is kept or drawn for it
    float motion_blur = 0.f;
    /// what every scene had before there was a choice
    anti_aliasing aliasing = anti_aliasing::SMAA;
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
    /// how far toward the picture's own exposure, the view's place in the kept
    ///  exposures, how much of the way it goes this frame, and what the picture's mean
    ///  brightness is drawn as
    glm::vec4 exposure{ 0.f };
    /// the least and the most the picture's own exposure may be
    glm::vec4 exposure_range{ 0.1f, 4.f, 0.f, 0.f };
  };

  /// what the light is multiplied by for a temperature: 1 at 0, bluer under, redder over
  glm::vec3 temperature_tint(float temperature);
  /// whether the bloom's passes have anything to do in a view. a probe's view has none:
  ///  what a probe takes is the lit picture before any of this
  bool draws_bloom(const post_settings& post, bool probe_view);
  /// game_picture: the view is the game's own picture, which alone has the vignette and
  ///  the grain. frame: a count of frames, for the grain's pattern
  post_uniforms post_uniforms_of(const post_settings& post, bool game_picture, bool probe_view, uint32_t frame);

  /// whether a view's exposure is taken from its own picture. a probe's view has the
  ///  exposure of none: what a probe takes is the lit picture before any
  bool meters_exposure(const post_settings& post, bool probe_view);
  /// how much of the way to the exposure its picture asks for a view goes in a frame so
  ///  long after its last: the same over a second at any frame rate. all of it for a view
  ///  not drawn for a second or more, or never
  float exposure_ease(float seconds, float speed);
  /// the exposure's part of what the shaders are given: view is the view's place in the
  ///  kept exposures, seconds how long ago it was last measured (under 0: never)
  void exposure_uniforms_of(post_uniforms& made, const post_settings& post, bool probe_view, uint32_t view, float seconds);

  /// whether a camera's picture has a depth of field: one with a defocus angle, and not
  ///  a probe's view
  bool draws_focus(float defocus_angle, bool probe_view);
  /// what the shaders are given of a camera's focus: how far before it a thing is sharp;
  ///  how far to each side a thing endlessly far is spread, as a share of the picture's
  ///  height; the most anything is spread, as the same share. all 0 with no depth of
  ///  field. the angles are in degrees, fov from the picture's top to its bottom
  glm::vec4 focus_uniforms_of(float defocus_angle, float focus_dist, float fov, bool probe_view);
  /// how far to each side a thing so far before the camera is spread, as a share of the
  ///  picture's height: what the shader does with the values above
  float focus_spread(const glm::vec4& focus, float distance);

  /// fog between a camera and what it sees. a scene says it (the Fog component); as it
  ///  stands here there is none
  struct fog_settings {
    glm::vec3 color{ 0.62f, 0.7f, 0.78f };
    /// how much of what is behind it a metre of fog hides, about. 0: no fog
    float density = 0.f;
    /// how far from the camera it begins
    float start = 0.f;
    /// above this height it thins, the faster the larger the falloff, and at a falloff
    ///  of 0 it is the same at every height. below it the fog is whole, never more
    float height = 0.f;
    float height_falloff = 0.f;
    /// the most it hides of a thing, however far
    float max_cover = 1.f;
    /// how much of it lies over the sky
    float sky = 1.f;
  };

  /// a box, square to the world, in which a camera has the Post Effects, the Fog or both
  ///  of the box's own object in place of the scene's
  struct post_volume {
    glm::vec3 place{ 0.f };
    glm::vec3 half_size{ 5.f };
    /// how far inside the box's side it is whole. at the side it is nothing
    float fade = 1.f;
    float weight = 1.f;
    /// one of a higher number is mixed in later, so it wins where two are about a camera
    int32_t priority = 0;
    bool has_post = false;
    post_settings post;
    bool has_fog = false;
    fog_settings fog;
  };

  /// what the shaders are given of the fog, for one view
  struct fog_uniforms {
    /// the colour, and the most it hides
    glm::vec4 color{ 0.f };
    /// density, where it begins, how fast it thins with height, the height it thins from
    glm::vec4 shape{ 0.f };
    /// how much of it lies over the sky
    glm::vec4 more{ 0.f };
  };

  /// how much of a volume a camera at eye has: nothing outside its box and at its side,
  ///  its weight from its fade inward
  float volume_weight(const post_volume& volume, const glm::vec3& eye);
  /// the scene's values mixed toward those of each volume about a camera, in the order
  ///  given (the scene gives them by priority). a volume with a Post Effects in a scene
  ///  with none mixes from the values a scene with none is drawn with
  post_settings post_at(const post_settings& scene, std::span<const post_volume> volumes, const glm::vec3& eye);
  /// the same for the fog. where one side has no fog only the density is mixed: a
  ///  volume's fog comes in, or the scene's goes out, in its own colour and shape
  fog_settings fog_at(const fog_settings& scene, std::span<const post_volume> volumes, const glm::vec3& eye);
  fog_uniforms fog_uniforms_of(const fog_settings& fog);

  /// whether a view's picture is blurred by what moved in it: the game's own picture
  ///  only, and not a probe's view
  bool draws_motion(const post_settings& post, bool game_picture, bool probe_view);
  /// whether any view of a frame may be: what the instances and poses of the frame
  ///  before are sent to the graphics card for
  bool keeps_motion(const post_settings& scene, std::span<const post_volume> volumes);
  /// what the shaders are given of it: the share of the frame's movement that is
  ///  spread, the most pixels to each side, and 1 where the view's movement is written
  ///  at all, which a view drawn with the temporal anti-aliasing has with no blur. all 0
  ///  with neither
  glm::vec4 motion_uniforms_of(const post_settings& post, bool game_picture, bool probe_view, anti_aliasing drawn);
  /// how many pixels to each side a thing that moved so many in the frame is spread:
  ///  what the shader does with the values above
  float motion_spread(const glm::vec4& motion, float pixels);

  /// what a view's edges are smoothed with. the temporal one is for the game's own
  ///  picture, and another view of a scene that says it has SMAA. a probe's view has
  ///  none: what a probe takes is the lit picture before any
  anti_aliasing aliasing_of(const post_settings& post, bool game_picture, bool probe_view);
  /// how far the temporal one shifts a picture in its frame, in pixels: under half of
  ///  one to each side, and the shifts of a round lie evenly over the pixel
  glm::vec2 temporal_shift(uint32_t frame);
  /// what the shaders are given of it: which one; the share taken from the kept picture
  ///  (0 with none kept, or not the temporal one); and the shift, 1 the picture's width
  ///  and its height
  glm::vec4 aliasing_uniforms_of(anti_aliasing drawn, bool kept, const glm::vec2& shift, const glm::ivec2& size);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_POST_EFFECTS_HPP
