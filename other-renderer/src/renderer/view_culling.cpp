/**
 * \file renderer/view_culling.cpp
 **/
#include "renderer/view_culling.hpp"

#include <algorithm>
#include <cmath>

#include "core/profiler.hpp"

namespace other {

  namespace {

    /// levels: the draw's, or none when the view chooses none. the bound is one that is there
    inline uint32_t level_in_view(const detail_level* levels, uint32_t count, const instance_bound& bound, const detail_view& view) {
      const float x = bound.center.x - view.eye.x;
      const float y = bound.center.y - view.eye.y;
      const float z = bound.center.z - view.eye.z;
      const float away = view.flat ? 1.f : std::sqrt(x * x + y * y + z * z);
      if (bound.hides_past > 0.f && away > bound.hides_past * view.lens) {
        return kDetailHidden;
      }
      if (count == 0) {
        return 0;
      }
      /// the part's size is its box's longest side, as the simplifier measured it, and
      ///  its nearest point is no nearer than the box's corners are from its middle
      const float longest = std::max(bound.half_size.x, std::max(bound.half_size.y, bound.half_size.z));
      const float nearest = view.flat ? 1.f : away - longest * 1.7320508f;
      if (nearest <= 0.f) {
        return 0;
      }
      /// a level's error as it is seen is its share of the size, over the distance,
      ///  through the lens: the coarsest that stays under what the view allows
      const float seen = longest * view.lens;
      const float allowed = view.error * nearest;
      for (uint32_t level = count; level > 0; --level) {
        if (levels[level - 1].error * seen <= allowed) {
          return level;
        }
      }
      return 0;
    }

  }  // namespace

  uint32_t detail_level_of(const draw_call& call, const instance_bound& bound, const detail_view& view) {
    if (view.lens <= 0.f || !bound.bounded()) {
      return 0;
    }
    const uint32_t count = view.error > 0.f ? std::min<uint32_t>(call.level_count, kMostDetailLevels) : 0;
    return level_in_view(call.levels.data(), count, bound, view);
  }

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

  void cull_draws(std::span<const draw_call> draws, std::span<const instance_bound> bounds, const frustum& volume, ostd::vector<uint32_t>& visible, culled_draws& out, const detail_view& view, bool casters_only) {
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
    size_t largest = 0;
    for (const draw_call& call : draws) {
      most += call.instance_count;
      largest = std::max<size_t>(largest, call.instance_count);
    }
    const bool choosing = view.lens > 0.f;
    if (choosing) {
      out.unordered.resize(largest);
      out.picked.resize(largest);
    }
    uint32_t* const unordered = out.unordered.data();
    uint8_t* const picked = out.picked.data();
    out.coarser = 0;
    out.hidden = 0;
    const size_t start = visible.size();
    visible.resize(start + most);
    uint32_t* const list = visible.data();
    uint32_t* next = list + start;
    const instance_bound* const bound = bounds.data();
    const size_t bounded = bounds.size();

    out.ranges.resize(draws.size());
    out.levels.resize(draws.size());
    culled_draws::range* const ranges = out.ranges.data();
    const draw_call* const calls = draws.data();
    for (size_t draw = 0; draw < draws.size(); ++draw) {
      uint32_t* const first = next;
      const uint32_t end = calls[draw].base_instance + calls[draw].instance_count;
      const detail_level* const levels = calls[draw].levels.data();
      const uint32_t level_count = choosing && view.error > 0.f ? std::min<uint32_t>(calls[draw].level_count, kMostDetailLevels) : 0;
      std::array<uint32_t, kMostDetailLevels + 1> counts{};
      for (uint32_t i = calls[draw].base_instance; i < end; ++i) {
        if (i < bounded && ((casters_only && !bound[i].casts) || (bound[i].layers & view.layers) == 0)) {
          continue;
        }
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
        if (!inside) {
          continue;
        }
        uint32_t level = 0;
        if (choosing && i < bounded && bound[i].half_size.x >= 0.f && (level_count > 0 || bound[i].hides_past > 0.f)) {
          level = level_in_view(levels, level_count, bound[i], view);
          if (level == kDetailHidden) {
            ++out.hidden;
            continue;
          }
        }
        if (level_count > 0) {
          picked[next - first] = static_cast<uint8_t>(level);
        }
        ++counts[level];
        *next++ = i;
      }
      const uint32_t count = static_cast<uint32_t>(next - first);
      /// some are at a coarser level: the stretch is put in the order of the levels, so
      ///  that each level's instances are side by side for its draw
      if (count != counts[0]) {
        std::copy(first, next, unordered);
        std::array<uint32_t, kMostDetailLevels + 1> at{};
        for (size_t level = 1; level <= kMostDetailLevels; ++level) {
          at[level] = at[level - 1] + counts[level - 1];
        }
        for (uint32_t i = 0; i < count; ++i) {
          first[at[picked[i]]++] = unordered[i];
        }
        out.coarser += count - counts[0];
      }
      ranges[draw] = { .first = static_cast<uint32_t>(first - list), .count = count };
      out.levels[draw] = counts;
    }
    visible.resize(static_cast<size_t>(next - list));
    out.passed = static_cast<uint32_t>(visible.size() - start);
    out.made = true;
  }

}  // namespace other
