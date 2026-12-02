/**
 * \file renderer/canvas_draw.hpp
 * what a canvas of game UI hands the renderer: flat triangles in the canvas's own units,
 * in runs that share a texture, and the matrices that put the canvas where it is drawn.
 * whoever makes one says when it has changed, and the renderer keeps what it was given
 * until then
 **/
#ifndef OTHER_RENDERER_RENDERER_CANVAS_DRAW_HPP
#define OTHER_RENDERER_RENDERER_CANVAS_DRAW_HPP

#include <span>

#include <glm/glm.hpp>

#include "core/defines.hpp"

#include "gpu_resource/renderer_resource.hpp"

namespace other {

  /// one corner of a flat thing on a canvas, from the canvas's bottom left
  struct canvas_vertex {
    glm::vec2 position{ 0.f };
    glm::vec2 uv{ 0.f };
    glm::vec4 color{ 1.f };
  };
  static_assert(sizeof(canvas_vertex) == 8 * sizeof(float), "canvas_vertex is what the canvas shader's three inputs are read from.");

  /// a run of a canvas's vertices drawn with one texture. with none it is its colour alone
  struct canvas_batch {
    resource_handle texture = {};
    uint32_t first_vertex = 0;
    uint32_t vertex_count = 0;
    /// above 0 the texture is a font's: its channels are distances to the edge of a
    ///  glyph, over this many of its pixels from outside to inside, and not a picture
    float distance_range = 0.f;
  };

  /// what a canvas is to the picture it is drawn in
  enum class canvas_place : uint8_t {
    /// flat over the game's picture. a view that is not the game's shows it in the world,
    ///  where the game's camera would see it fill the picture
    SCREEN = 0,
    /// in the world, over the finished picture and behind nothing
    WORLD_UI,
    /// in the world as a thing of it: behind what is in front, in the world's light
    IN_WORLD,
  };

  struct canvas_draw {
    /// the object the canvas is on: what its kept mesh is known by
    natural_t id = 0;
    /// another number whenever the vertices are made again. while it is the same the
    ///  renderer draws what it kept and reads none of the vertices
    uint64_t revision = 0;
    canvas_place place = canvas_place::SCREEN;
    /// for one on the screen: from the canvas's units to its place in the game's picture
    glm::mat4 to_clip{ 1.f };
    /// from the canvas's units to the world. neither changes the vertices: a canvas that
    ///  only moves is not made again
    glm::mat4 to_world{ 1.f };
    /// the point of the world it is taken to be at when what is farther is drawn first.
    ///  the canvases of the screen all have one, and so keep their own order
    glm::vec3 at{ 0.f };
    std::span<const canvas_vertex> vertices = {};
    std::span<const canvas_batch> batches = {};
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_CANVAS_DRAW_HPP
