/**
 * \file renderer/probe_grid.hpp
 * a scene's grid of probes as the renderer keeps it: a box cut into cells with a probe in
 * the middle of each, each drawn as a reflection probe is and kept as the light from all
 * round in a cube of the pipeline's. this says which probe is drawn next, and what the
 * shading is given
 **/
#ifndef OTHER_RENDERER_RENDERER_PROBE_GRID_HPP
#define OTHER_RENDERER_RENDERER_PROBE_GRID_HPP

#include <cstdint>

#include <glm/glm.hpp>

#include "core/defines.hpp"

#include "renderer/reflection_probes.hpp"

namespace other {

  /// as many cubes as the default pipeline's file gives the grid's array of them
  constexpr uint32_t kMostGridProbes = 64;
  /// a view is drawn for each: more a frame is a grid made sooner and a slower frame
  constexpr uint32_t kGridFacesAFrame = 2;

  /// the grid as its scene has it this frame
  struct grid_source {
    /// the object it is on
    natural_t object = 0;
    /// the middle of its box, which stands square to the world
    glm::vec3 place{ 0.f };
    glm::vec3 half_size{ 10.f, 2.5f, 10.f };
    /// cells each way, as asked for: grid_counts says what is drawn
    glm::uvec3 counts{ 4, 2, 4 };
    /// how far inside the box's side its light gives way to the sky's
    float fade = 1.f;
    float intensity = 1.f;
    /// counted up by whoever wants it drawn again
    uint32_t asked = 0;
  };

  /// a grid whose light is made, as the shading reads it
  struct shaded_grid {
    /// the box's least corner, and the fade
    glm::vec4 corner_fade{ 0.f };
    /// how far across the box is, and the strength
    glm::vec4 size_intensity{ 0.f };
    /// cells each way, and 1 where there is a grid to read
    glm::vec4 counts_made{ 0.f };
  };

  /// the cells each way a grid is drawn with: at least one, and no more than
  ///  kMostGridProbes in all, the largest count cut down first
  glm::uvec3 grid_counts(glm::uvec3 asked);
  /// which cube a cell's probe is kept in, and where the probe stands
  uint32_t grid_probe_slot(const glm::uvec3& counts, const glm::uvec3& cell);
  glm::vec3 grid_probe_place(const grid_source& grid, uint32_t slot);

  class probe_grid {
   public:
    /// told the scene's grid each frame, if it has one, and a number that is another
    ///  whenever the renderer took in something loaded
    void update(const opt<grid_source>& grid, uint64_t loaded);
    /// the face to draw next, if any. the same one until face_drawn
    probe_face next_face() const;
    void face_drawn();
    /// a probe is part drawn: its faces are in the cube they are taken into, and nothing
    ///  else is to be taken into that cube until it is done
    bool part_drawn() const { return drawing() && face > 0; }
    /// the cubes are other textures, or the scene is another: nothing is made
    void forget();

    const shaded_grid& shaded() const { return lit; }
    /// the grid asked for more probes than there are cubes for
    bool cut_down() const { return fewer; }

   private:
    grid_source source;
    glm::uvec3 counts{ 0 };
    shaded_grid lit;
    /// the probe being drawn, total() for none, and its next face
    uint32_t next = 0;
    uint32_t face = 0;
    uint32_t asked = 0;
    /// every probe has been drawn where the grid stands now
    bool made = false;
    bool fewer = false;
    uint64_t loaded_seen = ~0ull;
    uint32_t still_frames = 0;
    bool settled = false;

    uint32_t total() const { return counts.x * counts.y * counts.z; }
    bool drawing() const { return source.object != 0 && settled && next < total(); }
    void draw_all();
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_PROBE_GRID_HPP
