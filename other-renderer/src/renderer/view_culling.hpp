/**
 * \file renderer/view_culling.hpp
 * what each view draws of the frame's instances
 **/
#ifndef OTHER_RENDERER_RENDERER_VIEW_CULLING_HPP
#define OTHER_RENDERER_RENDERER_VIEW_CULLING_HPP

#include <array>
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
    /// times a view's lens: how far from the view's camera the whole thing is too small
    ///  to be drawn there. 0 for never
    float hides_past = 0.f;
    /// false for one that is in no shadow map
    bool casts = true;
    /// the layers it is in, a bit for each: a view draws it when it draws one of them
    uint32_t layers = ~0u;

    constexpr bool bounded() const { return half_size.x >= 0.f; }
  };

  /// from where a view looks, and how it chooses among a draw's levels
  struct detail_view {
    glm::vec3 eye{ 0.f };
    /// a length one unit away as a share of half the view's height: the projection's
    ///  [1][1]. 0: nothing is chosen, every instance is at its full detail and none hidden
    float lens = 0.f;
    /// the most a level may be from its part's own shape as it is seen, as a share of the
    ///  view's height. 0: every instance at its full detail
    float error = 0.f;
    /// the view does not narrow with distance: a thing is as large in it however far
    bool flat = false;
    /// the layers the view draws. an instance in none of them is in no list of it
    uint32_t layers = ~0u;
  };

  /// what detail_level_of says of an instance too small to be drawn
  constexpr uint32_t kDetailHidden = 0xFFFFFFFF;

  /// which of its draw's levels an instance is drawn at in a view: 0 its part's own
  ///  triangles, n the draw's levels[n - 1]. one with no bound is never chosen for
  uint32_t detail_level_of(const draw_call& call, const instance_bound& bound, const detail_view& view);

  /// a box where a matrix puts it, still a box along the world's axes. no bound for a box
  ///  that holds nothing or has no end
  instance_bound bound_in_world(const bounding_box& local, const glm::mat4& world);

  /// what a pass's draws are tested against
  enum class cull_against : uint8_t {
    NOTHING,          /// every instance is drawn
    VIEW,             /// what the camera sees
    SUN_SHADOW,       /// what the sun's shadow map covers
    LIGHT_SHADOW,     /// what a lamp's shadow map covers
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
    /// by draw: how many of its stretch are drawn at each level, its own triangles first.
    ///  the stretch is in that order
    ostd::vector<std::array<uint32_t, kMostDetailLevels + 1>> levels;
    uint32_t passed = 0;
    /// of those that passed, how many are at a coarser level than their own triangles
    uint32_t coarser = 0;
    /// inside the volume and too small there to be drawn
    uint32_t hidden = 0;
    /// false when the volume could not be made: the passes tested against it draw everything
    bool made = false;

    /// cull_draws's own, kept from one frame to the next: a draw's stretch and the level
    ///  of each of it before it is put in the order of the levels
    ostd::vector<uint32_t> unordered;
    ostd::vector<uint8_t> picked;
    /// what passed, for a view culled beside the others: each has its own list, put
    ///  after the others' once all are done. kept from one frame to the next
    ostd::vector<uint32_t> own;
  };

  /// each draw's instances that may be inside the volume, put side by side at the end of
  ///  visible as places in the frame's instances, in the order of the level the view draws
  ///  each at. an instance bounds has nothing for passes, at its full detail.
  ///  casters_only: for a shadow map, which one that does not cast is left out of
  void cull_draws(std::span<const draw_call> draws, std::span<const instance_bound> bounds, const frustum& volume, ostd::vector<uint32_t>& visible, culled_draws& out, const detail_view& view = {}, bool casters_only = false);

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_VIEW_CULLING_HPP
