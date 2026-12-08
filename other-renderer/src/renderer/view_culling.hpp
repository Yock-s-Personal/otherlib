/**
 * \file renderer/view_culling.hpp
 * what each view draws of the frame's instances
 **/
#ifndef OTHER_RENDERER_RENDERER_VIEW_CULLING_HPP
#define OTHER_RENDERER_RENDERER_VIEW_CULLING_HPP

#include <span>

#include <glm/glm.hpp>

#include "data-structures/std_container.hpp"
#include "math/bounding_box.hpp"
#include "math/frustum.hpp"

#include "renderer/draw_command.hpp"

namespace other {

  /// where an instance can be in the world: a box by its middle and half its size. one with
  ///  no bound is in every view
  struct instance_bound {
    glm::vec3 center{ 0.f };
    glm::vec3 half_size{ -1.f };

    constexpr bool bounded() const { return half_size.x >= 0.f; }
  };

  /// a box where a matrix puts it, still a box along the world's axes. no bound for a box
  ///  that holds nothing or has no end
  instance_bound bound_in_world(const bounding_box& local, const glm::mat4& world);

  /// what a pass's draws are tested against
  enum class cull_against : uint8_t {
    NOTHING,          /// every instance is drawn
    VIEW,             /// what the camera sees
    SUN_SHADOW,       /// what the sun's shadow map covers
    LIGHTING_VOLUME,  /// the box the voxels cover

    COUNT,
  };

  /// one view's draws of the frame against one volume
  struct culled_draws {
    struct range {
      uint32_t first = 0;
      uint32_t count = 0;
    };
    /// by draw: where its passing instances begin in the visible list and how many they are
    ostd::vector<range> ranges;
    uint32_t passed = 0;
    /// false when the volume could not be made: the passes tested against it draw everything
    bool made = false;
  };

  /// each draw's instances that may be inside the volume, put side by side at the end of
  ///  visible as places in the frame's instances. an instance bounds has nothing for passes
  void cull_draws(std::span<const draw_call> draws, std::span<const instance_bound> bounds, const frustum& volume, ostd::vector<uint32_t>& visible, culled_draws& out);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_VIEW_CULLING_HPP
