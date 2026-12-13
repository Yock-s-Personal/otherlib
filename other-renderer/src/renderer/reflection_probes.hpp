/**
 * \file renderer/reflection_probes.hpp
 * the scene's reflection probes as the renderer keeps them. a pipeline holds a fixed
 * number of cubes, a probe's light in each (probe-light.comp makes it as the sky's is
 * made); this says which probe each cube is, which one is to be drawn again, and what
 * the shading is given. a probe is drawn a face a frame
 **/
#ifndef OTHER_RENDERER_RENDERER_REFLECTION_PROBES_HPP
#define OTHER_RENDERER_RENDERER_REFLECTION_PROBES_HPP

#include <array>
#include <cstdint>
#include <span>

#include <glm/glm.hpp>

#include "core/defines.hpp"

namespace other {

  /// as many cubes as the default pipeline's file gives its array of them
  constexpr uint32_t kMostProbes = 8;
  constexpr uint32_t kProbeFaces = 6;
  /// frames the renderer must have taken in nothing new for, before a probe is drawn:
  ///  one drawn while a scene loads would be a picture of half of it
  constexpr uint32_t kProbeStillFrames = 30;

  /// a probe as its scene has it this frame
  struct probe_source {
    /// the object it is on
    natural_t object = 0;
    glm::vec3 place{ 0.f };
    /// from its place to a side of its box, which stands square to the world
    glm::vec3 half_size{ 5.f };
    /// how far inside the box's side its light gives way to the sky's
    float fade = 1.f;
    float intensity = 1.f;
    /// counted up by whoever wants it drawn again
    uint32_t asked = 0;
  };

  /// the face of a probe that a view is being drawn for
  struct probe_face {
    bool active = false;
    /// which cube of the pipeline's
    uint32_t slot = 0;
    uint32_t face = 0;
    /// the sixth: the probe's light is made from the six after it
    bool last = false;
    glm::vec3 place{ 0.f };
    /// a probe of the scene's grid, and slot a cube of the grid's: its light from all
    ///  round is made, and no mirror image
    bool grid = false;
  };

  /// a probe whose light is made, as the shading reads it
  struct shaded_probe {
    /// the middle of its box, and its fade
    glm::vec4 place_fade{ 0.f };
    /// from the middle to a side, and which cube
    glm::vec4 half_size_slot{ 0.f };
    /// where it was drawn from, and its strength
    glm::vec4 from_intensity{ 0.f };
  };

  /// the way a face of a cube looks, in the order the graphics API has the faces
  glm::vec3 probe_face_direction(uint32_t face);

  class probe_slots {
   public:
    /// told the scene's probes each frame, and a number that is another whenever the
    ///  renderer took in something loaded. says the face to draw this frame, if any
    probe_face next_face(std::span<const probe_source> probes, uint64_t loaded);
    /// the face next_face gave was drawn
    void face_drawn();
    /// the cubes are other textures (the pipelines were made again): nothing is made
    void forget();

    std::span<const shaded_probe> shaded() const { return { lit.data(), lit_count }; }
    /// probes the scene had this frame beyond what there are cubes for
    uint32_t left_out() const { return unplaced; }

   private:
    struct slot {
      natural_t object = 0;
      probe_source source;
      /// where the light it has was drawn from
      glm::vec3 drawn_from{ 0.f };
      uint32_t asked = 0;
      bool made = false;
      bool wanted = false;
    };

    std::array<slot, kMostProbes> slots{};
    std::array<shaded_probe, kMostProbes> lit{};
    uint32_t lit_count = 0;
    uint32_t unplaced = 0;
    /// the cube being drawn, kMostProbes for none, and its next face
    uint32_t drawing = kMostProbes;
    uint32_t face = 0;
    uint64_t loaded_seen = ~0ull;
    uint32_t still_frames = 0;
    bool settled = false;

    void place(std::span<const probe_source> probes);
    void list_lit();
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_REFLECTION_PROBES_HPP
