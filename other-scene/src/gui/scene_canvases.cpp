/**
 * \file gui/scene_canvases.cpp
 **/
#include "gui/scene_canvases.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>

#include "core/profiler.hpp"

#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "scene/scene.hpp"

namespace other {
  namespace gui {

    namespace {

      /// everything a canvas's triangles are made from, folded into one number. two
      ///  frames with the same number have the same triangles
      struct folded {
        uint64_t value = 0x9E3779B97F4A7C15ull;

        void word(uint64_t bits) {
          value = (value ^ bits) * 0xFF51AFD7ED558CCDull;
          value ^= value >> 32;
        }
        void add(float number) { word(std::bit_cast<uint32_t>(number)); }
        void add(const glm::vec2& pair) { word(std::bit_cast<uint64_t>(pair)); }
        void add(const glm::vec4& four) {
          uint64_t halves[2];
          std::memcpy(halves, &four, sizeof(halves));
          word(halves[0]);
          word(halves[1]);
        }
      };
      static_assert(sizeof(glm::vec2) == sizeof(uint64_t) && sizeof(glm::vec4) == 2 * sizeof(uint64_t), "folded reads vectors as whole words.");

      /// what marks the walk going down to an object's children and coming back, so that
      ///  the same objects in another shape of tree are another number
      constexpr uint64_t kDown = 0xD0;
      constexpr uint64_t kUp = 0xB0;
      /// in place of a texture that is named and not loaded
      constexpr uint64_t kWaiting = ~uint64_t{ 0 };

      double milliseconds_since(std::chrono::steady_clock::time_point then) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - then).count();
      }

      /// the first walk: nothing is laid out, the parts are only folded together
      void fold(scene& s, const scene_tree::node* node, const texture_lookup& textures, folded& into, size_t& elements) {
        for (const scene_tree::node* child : node->children) {
          const scene_object* object = child->object;
          if (object == nullptr || !object->visible || s.get_component<ui_canvas_component>(object) != nullptr) {
            continue;
          }

          into.word(object->id);
          if (const ui_rect_component* area = s.get_component<ui_rect_component>(object); area != nullptr) {
            ++elements;
            into.add(area->anchor_min);
            into.add(area->anchor_max);
            into.add(area->offset_min);
            into.add(area->offset_max);

            if (const ui_image_component* image = s.get_component<ui_image_component>(object); image != nullptr && image->visible) {
              into.add(image->tint);
              if (image->texture_asset_id == 0) {
                into.word(0);
              } else {
                const opt<resource_handle> texture = textures ? textures(image->texture_asset_id) : std::nullopt;
                into.word(texture.has_value() ? texture->id : kWaiting);
              }
            }
          }

          if (!child->children.empty()) {
            into.word(kDown);
            fold(s, child, textures, into, elements);
            into.word(kUp);
          }
        }
      }

      struct made_canvas {
        ostd::vector<canvas_vertex>& vertices;
        ostd::vector<canvas_batch>& batches;
        ostd::vector<placed_element>& elements;
      };

      /// two triangles over a rectangle. a texture's first row is the picture's top, so
      ///  the top corners read from the top of the texture
      void quad(made_canvas& made, const rect& area, const glm::vec4& color, const resource_handle& texture) {
        if (area.empty() || color.a <= 0.f) {
          return;
        }

        if (made.batches.empty() || made.batches.back().texture.id != texture.id) {
          made.batches.push_back({ .texture = texture, .first_vertex = static_cast<uint32_t>(made.vertices.size()), .vertex_count = 0 });
        }
        made.batches.back().vertex_count += 6;

        const canvas_vertex bottom_left{ .position = area.min, .uv = { 0.f, 1.f }, .color = color };
        const canvas_vertex bottom_right{ .position = { area.max.x, area.min.y }, .uv = { 1.f, 1.f }, .color = color };
        const canvas_vertex top_right{ .position = area.max, .uv = { 1.f, 0.f }, .color = color };
        const canvas_vertex top_left{ .position = { area.min.x, area.max.y }, .uv = { 0.f, 0.f }, .color = color };
        made.vertices.insert(made.vertices.end(), { bottom_left, bottom_right, top_right, bottom_left, top_right, top_left });
      }

      /// the second walk, only for a canvas the first found changed: each rectangle from
      ///  its parent's, and what is drawn in it. an object with no rectangle of its own
      ///  hands its parent's on to its children
      void make(scene& s, const scene_tree::node* node, const rect& parent, const texture_lookup& textures, made_canvas& made) {
        for (const scene_tree::node* child : node->children) {
          const scene_object* object = child->object;
          if (object == nullptr || !object->visible || s.get_component<ui_canvas_component>(object) != nullptr) {
            continue;
          }

          rect area = parent;
          if (const ui_rect_component* own = s.get_component<ui_rect_component>(object); own != nullptr) {
            area = child_rect(parent, *own);
            made.elements.push_back({ .object = object->id, .area = area });

            if (const ui_image_component* image = s.get_component<ui_image_component>(object); image != nullptr && image->visible) {
              if (image->texture_asset_id == 0) {
                quad(made, area, image->tint, {});
              } else if (const opt<resource_handle> texture = textures ? textures(image->texture_asset_id) : std::nullopt; texture.has_value()) {
                quad(made, area, image->tint, *texture);
              }
            }
          }

          if (!child->children.empty()) {
            make(s, child, area, textures, made);
          }
        }
      }

    }  // namespace

    std::span<const canvas_draw> scene_canvases::update(scene& s, const glm::vec2& view_size, const texture_lookup& textures) {
      PROFILE_SECTION("scene_canvases::update");
      const auto began = std::chrono::steady_clock::now();
      ++updates;
      last_counts.canvases = 0;
      last_counts.elements = 0;
      last_counts.made_again = 0;
      last_counts.made_ms = 0.0;
      drawn.clear();
      frame.clear();

      s.each_component<ui_canvas_component>([&](const auto& handle, const ui_canvas_component& canvas) {
        const scene_object* object = handle.object;
        if (object == nullptr || !object->visible || !canvas.visible || canvas.space != canvas_space::SCREEN) {
          return;
        }
        const scene_tree::node* node = s.node_of(object);
        if (node == nullptr) {
          return;
        }

        const rect whole = canvas_rect(canvas, view_size);
        folded hash;
        hash.add(whole.max);
        size_t elements = 0;
        fold(s, node, textures, hash, elements);

        kept_canvas& canvas_kept = kept[object->id];
        canvas_kept.seen = updates;
        ++last_counts.canvases;
        last_counts.elements += elements;

        if (!canvas_kept.made || canvas_kept.hash != hash.value) {
          PROFILE_SECTION("scene_canvases::update--make");
          const auto making = std::chrono::steady_clock::now();
          canvas_kept.vertices.clear();
          canvas_kept.batches.clear();
          canvas_kept.elements.clear();
          made_canvas made{ .vertices = canvas_kept.vertices, .batches = canvas_kept.batches, .elements = canvas_kept.elements };
          make(s, node, whole, textures, made);

          canvas_kept.hash = hash.value;
          canvas_kept.revision = next_revision++;
          canvas_kept.made = true;
          ++last_counts.made_again;
          ++last_counts.made_in_all;
          last_counts.made_ms += milliseconds_since(making);
        }

        drawn.push_back({
          .order = canvas.order,
          .draw = {
            .id = object->id,
            .revision = canvas_kept.revision,
            .to_clip = canvas_to_clip(canvas, view_size),
            .vertices = canvas_kept.vertices,
            .batches = canvas_kept.batches,
          },
        });
      });

      /// a canvas that is gone, or hidden, gives up what was kept for it
      if (kept.size() != drawn.size()) {
        std::erase_if(kept, [this](const auto& entry) -> bool { return entry.second.seen != updates; });
      }

      /// by their number, and by their object for the same number: an object made later
      ///  is over one made earlier
      std::ranges::sort(drawn, [](const drawn_canvas& a, const drawn_canvas& b) -> bool {
        return a.order != b.order ? a.order < b.order : a.draw.id < b.draw.id;
      });
      for (const drawn_canvas& canvas : drawn) {
        frame.push_back(canvas.draw);
      }

      last_counts.update_ms = milliseconds_since(began);
      return frame;
    }

    std::span<const placed_element> scene_canvases::elements_of(natural_t canvas_object) const {
      const auto itr = kept.find(canvas_object);
      if (itr == kept.end()) {
        return {};
      }
      return itr->second.elements;
    }

    void scene_canvases::clear() {
      kept.clear();
      drawn.clear();
      frame.clear();
      last_counts = {};
    }

  }  // namespace gui
}  // namespace other
