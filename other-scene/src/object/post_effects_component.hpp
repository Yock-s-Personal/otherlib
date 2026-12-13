/**
 * \file object/post_effects_component.hpp
 * how a scene's lit picture is finished: exposure and tone curve, bloom, colour grading,
 * vignette and grain. the first one found in a scene says it, and a scene with none is
 * drawn with the pipeline's own exposure and none of the rest. one just added changes
 * nothing: every effect begins at nothing
 **/
#ifndef OTHER_SCENE_OBJECT_POST_EFFECTS_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_POST_EFFECTS_COMPONENT_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "renderer/post_effects.hpp"

namespace other {

  struct post_effects_component {
    float exposure = 0.6f;
    /// a tone_curve. 32 bits wide where the enum is 8: a reflected field is read and
    ///  written by its own width
    uint32_t tone_curve = 0;
    float bloom = 0.f;
    float bloom_threshold = 1.f;
    float bloom_spread = 0.5f;
    float contrast = 1.f;
    float saturation = 1.f;
    glm::vec3 color_filter = { 1.f, 1.f, 1.f };
    float temperature = 0.f;
    float vignette = 0.f;
    float vignette_size = 0.5f;
    float grain = 0.f;
    float auto_exposure = 0.f;
    float exposure_min = 0.1f;
    float exposure_max = 4.f;
    float exposure_speed = 2.f;
    float motion_blur = 0.f;
    /// an anti_aliasing, as wide as the tone curve is and for the same reason
    uint32_t anti_aliasing = static_cast<uint32_t>(other::anti_aliasing::SMAA);
  };

}  // namespace other

OTHER_REFLECT(
  other::post_effects_component,
  field(exposure, other::attr::serializable("Exposure"), other::attr::clamp<float>(0.0f, 16.0f),
        other::attr::tooltip("How bright the scene is taken to be: the lit picture is multiplied by this before the tone curve. With no Post Effects in a scene it is the pipeline's own, 0.6.")),
  field(tone_curve, other::attr::serializable("Tone Curve"), other::attr::enum_of<other::tone_curve>(),
        other::attr::tooltip("How the brightest of the picture is brought down into what a screen can show. None cuts off what is brighter than white.")),
  field(bloom, other::attr::serializable("Bloom"), other::attr::clamp<float>(0.0f, 4.0f),
        other::attr::tooltip("How strong the glow about what is bright is. At 0 there is none and it costs nothing.")),
  field(bloom_threshold, other::attr::serializable("Bloom Threshold"), other::attr::clamp<float>(0.0f, 64.0f),
        other::attr::tooltip("How bright a place is before it glows, in the lit picture's own numbers: a white matt thing in the sun is about 1.")),
  field(bloom_spread, other::attr::serializable("Bloom Spread"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("0 keeps the glow close about what makes it, 1 spreads it wide.")),
  field(contrast, other::attr::serializable("Contrast"), other::attr::clamp<float>(0.0f, 2.0f),
        other::attr::tooltip("1 leaves the picture as it is. Under it flatter, over it harder.")),
  field(saturation, other::attr::serializable("Saturation"), other::attr::clamp<float>(0.0f, 2.0f),
        other::attr::tooltip("1 leaves the colours as they are. 0 is grey.")),
  field(color_filter, other::attr::serializable("Color Filter"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("What the picture's light is multiplied by. White leaves it as it is.")),
  field(temperature, other::attr::serializable("Temperature"), other::attr::clamp<float>(-1.0f, 1.0f),
        other::attr::tooltip("Under 0 cooler (bluer), over 0 warmer (redder).")),
  field(vignette, other::attr::serializable("Vignette"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How dark the picture's corners are drawn. In the game's picture only, not in the Scene view.")),
  field(vignette_size, other::attr::serializable("Vignette Size"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How far from the picture's middle the darkening begins: 0 at the middle, 1 at the corners.")),
  field(grain, other::attr::serializable("Grain"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How strong the film grain is. In the game's picture only, not in the Scene view, and under the game's UI.")),
  field(auto_exposure, other::attr::serializable("Auto Exposure"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How far the exposure goes from the one set toward the one each view's own picture asks for: a dark place is drawn brighter and a bright one darker. At 0 it is the Exposure set and costs nothing. Exposure still makes the whole brighter or darker.")),
  field(exposure_min, other::attr::serializable("Exposure Min"), other::attr::clamp<float>(0.001f, 64.0f),
        other::attr::tooltip("The least the exposure taken from the picture may be: how far a bright place is darkened.")),
  field(exposure_max, other::attr::serializable("Exposure Max"), other::attr::clamp<float>(0.001f, 64.0f),
        other::attr::tooltip("The most the exposure taken from the picture may be: how far a dark place is brightened.")),
  field(exposure_speed, other::attr::serializable("Exposure Speed"), other::attr::clamp<float>(0.0f, 60.0f),
        other::attr::tooltip("How fast the exposure follows the picture. At 2 it has closed most of a change in half a second.")),
  field(motion_blur, other::attr::serializable("Motion Blur"), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("How much of what moved in a frame is spread along its way: the share of the frame a camera's shutter is open. At 0 there is none and it costs nothing; 0.5 is a film camera's. In the game's picture only, not in the Scene view.")),
  field(anti_aliasing, other::attr::serializable("Anti-Aliasing"), other::attr::enum_of<other::anti_aliasing>(),
        other::attr::tooltip("How the picture's edges are smoothed. FXAA is the cheapest and the softest, SMAA what a scene with no Post Effects has. Temporal mixes each frame into the ones before, which also steadies what glitters; it is for the game's picture only, and the Scene view is drawn with SMAA.")))

#endif  // OTHER_SCENE_OBJECT_POST_EFFECTS_COMPONENT_HPP
