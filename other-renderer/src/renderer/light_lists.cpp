/**
 * \file renderer/light_lists.cpp
 **/
#include "renderer/light_lists.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/profiler.hpp"

namespace other {

  namespace {

    /// a little more than a light's range: a place at the very edge of its reach, where it
    ///  has come to nothing, may be found a cell over by the shader's own sums
    constexpr float kReachWiden = 1.001f;

    /// between which two slopes (how far to the side over how far in front) a ball is seen
    ///  from the eye, of the part of it that is past the near plane. to_side and in_front
    ///  are its middle, in the plane of that side and the way the view looks
    void seen_between(const float to_side, const float in_front, const float radius, const float near_plane, float& low, float& high) {
      low = -std::numeric_limits<float>::max();
      high = std::numeric_limits<float>::max();
      /// where the ball's edge crosses the near plane, when it does
      const float crossing = radius * radius - (near_plane - in_front) * (near_plane - in_front);
      const bool crosses = crossing > 0.f;
      const float half = crosses ? std::sqrt(crossing) : 0.f;
      const float away = to_side * to_side + in_front * in_front;
      /// the eye is inside it: it is seen as far as where it crosses the near plane
      if (away <= radius * radius) {
        if (crosses) {
          low = (to_side - half) / near_plane;
          high = (to_side + half) / near_plane;
        }
        return;
      }
      /// the two lines from the eye that touch it. one that touches it nearer than the
      ///  near plane is not seen, and the crossing is its edge that side
      const float touch = std::sqrt(away - radius * radius);
      const float low_front = to_side * radius + in_front * touch;
      if (low_front * touch >= near_plane * away) {
        low = (to_side * touch - in_front * radius) / low_front;
      } else if (crosses) {
        low = (to_side - half) / near_plane;
      }
      const float high_front = in_front * touch - to_side * radius;
      if (high_front * touch >= near_plane * away) {
        high = (to_side * touch + in_front * radius) / high_front;
      } else if (crosses) {
        high = (to_side + half) / near_plane;
      }
    }

    /// the cells between two places of the view (-1 to 1) one way. false: none of it is seen
    bool cells_between(const float low, const float high, const uint32_t count, uint32_t& first, uint32_t& last) {
      if (high < -1.f || low > 1.f) {
        return false;
      }
      const float most = static_cast<float>(count - 1);
      first = static_cast<uint32_t>(std::clamp(std::floor((low * 0.5f + 0.5f) * static_cast<float>(count)), 0.f, most));
      last = static_cast<uint32_t>(std::clamp(std::floor((high * 0.5f + 0.5f) * static_cast<float>(count)), 0.f, most));
      return true;
    }

  }  // namespace

  void make_light_lists(const std::span<const gpu::light> lights, const light_list_view& view, light_lists& lists) {
    PROFILE_SECTION("make_light_lists");
    lists.grid = glm::uvec3{ 0 };
    lists.listed = 0;
    lists.cells.clear();
    lists.packed.clear();

    /// a view with no vanishing point has no depth to cut by ratio, and none is drawn today
    const glm::mat4& lens = view.projection;
    const bool perspective = std::abs(lens[2][3] + 1.f) < 1e-4f && std::abs(lens[3][3]) < 1e-4f;
    if (lights.empty() || !perspective || view.near_plane <= 0.f || view.far_plane <= view.near_plane) {
      return;
    }
    /// the first cell ends where the second begins: at the first depth that is cut by ratio
    const float nearest = std::max(view.near_plane, view.far_plane * kLightGridNearest);
    const float depth_scale = static_cast<float>(kLightGridDeep - 1) / std::log(view.far_plane / nearest);
    const float depth_bias = 1.f - std::log(nearest) * depth_scale;
    const auto slice_of = [&](const float depth) -> uint32_t {
      return static_cast<uint32_t>(std::clamp(std::floor(std::log(depth) * depth_scale + depth_bias), 0.f, static_cast<float>(kLightGridDeep - 1)));
    };

    const glm::uvec3 every{ kLightGridAcross - 1, kLightGridDown - 1, kLightGridDeep - 1 };
    const size_t most = lights.size() * kLightGridCells / 2;
    size_t listed = 0;
    for (uint32_t i = 0; i < lights.size(); ++i) {
      const gpu::light& lit = lights[i];
      light_cells in{ .light = i, .first = glm::uvec3{ 0 }, .last = every };
      if (lit.light_type != gpu::light::kDirection) {
        /// a point or a spot light is seen where the ball of its range is. a spot light's
        ///  cone is not cut closer than that
        if (lit.range <= 0.f) {
          continue;
        }
        const float radius = lit.range * kReachWiden;
        const glm::vec3 middle = glm::vec3(view.view * glm::vec4(glm::vec3(lit.position), 1.f));
        const float in_front = -middle.z;
        if (in_front + radius <= view.near_plane || in_front - radius >= view.far_plane) {
          continue;
        }
        float low = 0.f;
        float high = 0.f;
        seen_between(middle.x, in_front, radius, view.near_plane, low, high);
        const float left = low * lens[0][0] - lens[2][0];
        const float right = high * lens[0][0] - lens[2][0];
        if (!cells_between(std::min(left, right), std::max(left, right), kLightGridAcross, in.first.x, in.last.x)) {
          continue;
        }
        seen_between(middle.y, in_front, radius, view.near_plane, low, high);
        const float lower = low * lens[1][1] - lens[2][1];
        const float upper = high * lens[1][1] - lens[2][1];
        if (!cells_between(std::min(lower, upper), std::max(lower, upper), kLightGridDown, in.first.y, in.last.y)) {
          continue;
        }
        in.first.z = slice_of(std::max(in_front - radius, view.near_plane));
        in.last.z = slice_of(std::min(in_front + radius, view.far_plane));
      }
      const glm::uvec3 size = in.last - in.first + glm::uvec3{ 1 };
      listed += static_cast<size_t>(size.x) * size.y * size.z;
      if (listed > most) {
        lists.cells.clear();
        return;
      }
      lists.cells.push_back(in);
    }

    /// how many each cell has, then where each cell's begin, then the lights themselves:
    ///  in the lights' own order, so the shading adds them up in the order it always has
    lists.packed.assign(static_cast<size_t>(kLightGridCells) * 2 + listed, 0u);
    const auto each_cell = [&](const light_cells& in, const auto& fn) -> void {
      for (uint32_t z = in.first.z; z <= in.last.z; ++z) {
        for (uint32_t y = in.first.y; y <= in.last.y; ++y) {
          const uint32_t row = (z * kLightGridDown + y) * kLightGridAcross;
          for (uint32_t x = in.first.x; x <= in.last.x; ++x) {
            fn((row + x) * 2);
          }
        }
      }
    };
    for (const light_cells& in : lists.cells) {
      each_cell(in, [&](const uint32_t cell) -> void { ++lists.packed[cell + 1]; });
    }
    uint32_t begins = kLightGridCells * 2;
    for (uint32_t cell = 0; cell < kLightGridCells * 2; cell += 2) {
      lists.packed[cell] = begins;
      begins += lists.packed[cell + 1];
      lists.packed[cell + 1] = 0;
    }
    for (const light_cells& in : lists.cells) {
      each_cell(in, [&](const uint32_t cell) -> void {
        lists.packed[lists.packed[cell] + lists.packed[cell + 1]] = in.light;
        ++lists.packed[cell + 1];
      });
    }

    lists.grid = glm::uvec3{ kLightGridAcross, kLightGridDown, kLightGridDeep };
    lists.depth_scale = depth_scale;
    lists.depth_bias = depth_bias;
    lists.to_view = view.projection * view.view;
    lists.listed = listed;
  }

}  // namespace other
