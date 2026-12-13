/**
 * \file renderer/light_lists.hpp
 * which lights reach each part of a view: the view is cut into cells across, down and in
 * depth, and each cell has the lights whose reach is seen in it. the shading goes through
 * its own cell's lights and not through every light of the scene
 **/
#ifndef OTHER_RENDERER_RENDERER_LIGHT_LISTS_HPP
#define OTHER_RENDERER_RENDERER_LIGHT_LISTS_HPP

#include <cstdint>
#include <span>

#include <glm/glm.hpp>

#include "data-structures/std_container.hpp"

#include "renderer/gpu_structs.hpp"

namespace other {

  constexpr uint32_t kLightGridAcross = 16;
  constexpr uint32_t kLightGridDown = 9;
  /// in depth the first cell is everything nearer than kLightGridNearest of the way to the
  ///  view's far plane, and each one after it so many times farther than the one before,
  ///  out to the far plane. cut from the near plane itself, half of them would be spent on
  ///  the first step before the camera
  constexpr uint32_t kLightGridDeep = 24;
  constexpr float kLightGridNearest = 0.005f;
  constexpr uint32_t kLightGridCells = kLightGridAcross * kLightGridDown * kLightGridDeep;

  /// what the lists are made for
  struct light_list_view {
    glm::mat4 view{ 1.f };
    glm::mat4 projection{ 1.f };
    float near_plane = 0.1f;
    float far_plane = 100.f;
  };

  /// the cells of a light: the first and the last each way
  struct light_cells {
    uint32_t light = 0;
    glm::uvec3 first{ 0 };
    glm::uvec3 last{ 0 };
  };

  struct light_lists {
    /// how many cells across, down and deep. none across: the view has no lists, and the
    ///  shading goes through every light
    glm::uvec3 grid{ 0 };
    /// how deep a cell a depth is in: the whole part of log(depth) * depth_scale + depth_bias
    float depth_scale = 0.f;
    float depth_bias = 0.f;
    /// world to the view's clip space: the shading finds its cell with the matrix the
    ///  lists were made with
    glm::mat4 to_view{ 1.f };
    /// as the shader reads it: two numbers a cell (where its lights begin in here, and how
    ///  many they are), then every cell's lights, a cell's in the order the lights are in
    ostd::vector<uint32_t> packed;
    /// how many lights are in all the lists together
    size_t listed = 0;
    /// kept from frame to frame so it is not made again each time
    ostd::vector<light_cells> cells;
  };

  /// the lists of a view. it is left with none when it is not a perspective one, and when
  ///  the lists would be longer than half of every light in every cell: the lights then
  ///  reach nearly everything, and going through a list of them saves little
  void make_light_lists(std::span<const gpu::light> lights, const light_list_view& view, light_lists& lists);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_LIGHT_LISTS_HPP
