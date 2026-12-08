/**
 * \file renderer/view_culling.cpp
 **/
#include "renderer/view_culling.hpp"

#include <cmath>

#include "core/profiler.hpp"

namespace other {

  instance_bound bound_in_world(const bounding_box& local, const glm::mat4& world) {
    const glm::vec3 half = (local.max - local.min) * 0.5f;
    /// a box that holds nothing has its least corner past its greatest
    if (!(half.x >= 0.f && half.y >= 0.f && half.z >= 0.f) || !std::isfinite(half.x) || !std::isfinite(half.y) || !std::isfinite(half.z)) {
      return {};
    }
    const glm::vec3 mid = (local.max + local.min) * 0.5f;

    /// the middle goes through the matrix; the size through its absolute values, which is
    ///  the box round all eight moved corners without moving them
    const glm::vec4& x = world[0];
    const glm::vec4& y = world[1];
    const glm::vec4& z = world[2];
    const glm::vec4& w = world[3];
    instance_bound bound;
    bound.center = glm::vec3{
      x.x * mid.x + y.x * mid.y + z.x * mid.z + w.x,
      x.y * mid.x + y.y * mid.y + z.y * mid.z + w.y,
      x.z * mid.x + y.z * mid.y + z.z * mid.z + w.z,
    };
    bound.half_size = glm::vec3{
      std::abs(x.x) * half.x + std::abs(y.x) * half.y + std::abs(z.x) * half.z,
      std::abs(x.y) * half.x + std::abs(y.y) * half.y + std::abs(z.y) * half.z,
      std::abs(x.z) * half.x + std::abs(y.z) * half.y + std::abs(z.z) * half.z,
    };
    return bound;
  }

  void cull_draws(std::span<const draw_call> draws, std::span<const instance_bound> bounds, const frustum& volume, ostd::vector<uint32_t>& visible, culled_draws& out) {
    PROFILE_SECTION("cull_draws");
    /// every instance of every view, every frame, and an unoptimised build pays for each
    ///  call: the sides as plain numbers, each with its normal's sizes beside it, and the
    ///  lists through their own pointers. the test is frustum::intersects, written out
    struct side {
      float x, y, z;
      float size_x, size_y, size_z;
      float distance;
    };
    side sides[frustum::kPlaneCount];
    for (size_t i = 0; i < frustum::kPlaneCount; ++i) {
      const plane& p = volume.planes[i];
      sides[i] = { p.normal.x, p.normal.y, p.normal.z, std::abs(p.normal.x), std::abs(p.normal.y), std::abs(p.normal.z), p.distance };
    }

    size_t most = 0;
    for (const draw_call& call : draws) {
      most += call.instance_count;
    }
    const size_t start = visible.size();
    visible.resize(start + most);
    uint32_t* const list = visible.data();
    uint32_t* next = list + start;
    const instance_bound* const bound = bounds.data();
    const size_t bounded = bounds.size();

    out.ranges.resize(draws.size());
    culled_draws::range* const ranges = out.ranges.data();
    const draw_call* const calls = draws.data();
    for (size_t draw = 0; draw < draws.size(); ++draw) {
      const uint32_t* const first = next;
      const uint32_t end = calls[draw].base_instance + calls[draw].instance_count;
      for (uint32_t i = calls[draw].base_instance; i < end; ++i) {
        bool inside = true;
        if (i < bounded && bound[i].half_size.x >= 0.f) {
          const glm::vec3& mid = bound[i].center;
          const glm::vec3& half = bound[i].half_size;
          for (size_t s = 0; s < frustum::kPlaneCount; ++s) {
            const side& of = sides[s];
            if (of.x * mid.x + of.y * mid.y + of.z * mid.z - of.distance < -(of.size_x * half.x + of.size_y * half.y + of.size_z * half.z)) {
              inside = false;
              break;
            }
          }
        }
        if (inside) {
          *next++ = i;
        }
      }
      ranges[draw] = { .first = static_cast<uint32_t>(first - list), .count = static_cast<uint32_t>(next - first) };
    }
    visible.resize(static_cast<size_t>(next - list));
    out.passed = static_cast<uint32_t>(visible.size() - start);
    out.made = true;
  }

}  // namespace other
