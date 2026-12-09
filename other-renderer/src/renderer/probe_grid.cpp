/**
 * \file renderer/probe_grid.cpp
 **/
#include "renderer/probe_grid.hpp"

#include <algorithm>

namespace other {

  glm::uvec3 grid_counts(glm::uvec3 asked) {
    asked = glm::max(asked, glm::uvec3(1));
    while (asked.x * asked.y * asked.z > kMostGridProbes) {
      if (asked.x >= asked.y && asked.x >= asked.z) {
        --asked.x;
      } else if (asked.y >= asked.z) {
        --asked.y;
      } else {
        --asked.z;
      }
    }
    return asked;
  }

  uint32_t grid_probe_slot(const glm::uvec3& counts, const glm::uvec3& cell) {
    return cell.x + counts.x * (cell.y + counts.y * cell.z);
  }

  glm::vec3 grid_probe_place(const grid_source& grid, const uint32_t slot) {
    const glm::uvec3 counts = grid_counts(grid.counts);
    const glm::uvec3 cell{ slot % counts.x, (slot / counts.x) % counts.y, slot / (counts.x * counts.y) };
    /// the middle of its cell
    const glm::vec3 along = (glm::vec3(cell) + 0.5f) / glm::vec3(counts);
    return grid.place - grid.half_size + along * grid.half_size * 2.f;
  }

  void probe_grid::draw_all() {
    next = 0;
    face = 0;
  }

  void probe_grid::update(const opt<grid_source>& grid, const uint64_t loaded) {
    if (!grid.has_value() || grid->object == 0) {
      source = {};
      counts = glm::uvec3(0);
      made = false;
      fewer = false;
      lit = {};
      return;
    }

    const glm::uvec3 drawn_with = grid_counts(grid->counts);
    fewer = drawn_with != glm::max(grid->counts, glm::uvec3(1));
    /// another grid, or this one where it was not: what is in the cubes is not its light
    if (grid->object != source.object || grid->place != source.place || grid->half_size != source.half_size || drawn_with != counts) {
      counts = drawn_with;
      asked = grid->asked;
      made = false;
      draw_all();
    } else if (grid->asked != asked) {
      asked = grid->asked;
      draw_all();
    }
    source = *grid;

    /// what was drawn before the renderer took in the last of what was loading is drawn
    ///  again, once it has taken in nothing more for a while
    if (loaded != loaded_seen) {
      loaded_seen = loaded;
      still_frames = 0;
      settled = false;
    } else if (!settled && ++still_frames >= kProbeStillFrames) {
      settled = true;
      draw_all();
    }

    lit = {};
    if (made) {
      lit = {
        .corner_fade = glm::vec4(source.place - source.half_size, std::max(source.fade, 0.f)),
        .size_intensity = glm::vec4(glm::max(source.half_size * 2.f, glm::vec3(1e-3f)), std::max(source.intensity, 0.f)),
        .counts_made = glm::vec4(glm::vec3(counts), 1.f),
      };
    }
  }

  probe_face probe_grid::next_face() const {
    if (!drawing()) {
      return {};
    }
    return { .active = true, .slot = next, .face = face, .last = face + 1 == kProbeFaces, .place = grid_probe_place(source, next), .grid = true };
  }

  void probe_grid::face_drawn() {
    if (!drawing()) {
      return;
    }
    if (++face < kProbeFaces) {
      return;
    }
    face = 0;
    if (++next < total()) {
      return;
    }
    /// the first time, what the probes saw was lit by the open sky, in a room too: once
    ///  more, by the light just made
    if (!made) {
      next = 0;
    }
    made = true;
  }

  void probe_grid::forget() {
    made = false;
    lit = {};
    draw_all();
  }

}  // namespace other
