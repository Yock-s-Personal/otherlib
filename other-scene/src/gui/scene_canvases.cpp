/**
 * \file gui/scene_canvases.cpp
 **/
#include "gui/scene_canvases.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>

#include <xxHash/xxh3.h>

#include "core/profiler.hpp"

#include "object/ui_button_component.hpp"
#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "object/ui_text_component.hpp"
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
      /// before the rectangle of an object that has one of its own
      constexpr uint64_t kOwnRectangle = 0xA0;
      /// in place of a texture or a font that is named and not loaded
      constexpr uint64_t kWaiting = ~uint64_t{ 0 };

      /// where the textures and the fonts that elements name are looked up, and what
      ///  the pointer is doing to the buttons
      struct sources {
        const texture_lookup& textures;
        const font_lookup& fonts;
        const pointed& pointer;
      };

      /// the tint a button has for what is being done to it. held, by the submit key or
      ///  by the pointer while it is still on it, it is pressed; under the pointer with no
      ///  other button held it is hovered; with the focus, when the keys or a gamepad
      ///  were used last, it is focused
      const glm::vec4& tint_of(const ui_button_component& button, natural_t object, const pointed& pointer) {
        if (!button.interactable) {
          return button.disabled;
        }
        if (pointer.pressed == object) {
          return pointer.hovered == object || pointer.held_by_key ? button.pressed : button.normal;
        }
        if (pointer.hovered == object && pointer.pressed == 0) {
          return button.hovered;
        }
        return pointer.focused == object && pointer.focus_shown ? button.focused : button.normal;
      }

      double milliseconds_since(std::chrono::steady_clock::time_point then) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - then).count();
      }

      /// the first walk: nothing is laid out, the parts are only folded together. what
      ///  is drawn on an object is folded whether it has a rectangle of its own or uses
      ///  the one above it
      void fold(scene& s, const scene_tree::node* node, bool in_rectangle, const sources& from, folded& into, size_t& elements) {
        for (const scene_tree::node* child : node->children) {
          const scene_object* object = child->object;
          if (object == nullptr || !object->visible || !object->active || s.get_component<ui_canvas_component>(object) != nullptr) {
            continue;
          }

          into.word(object->id);
          const ui_rect_component* area = s.get_component<ui_rect_component>(object);
          const ui_button_component* button = s.get_component<ui_button_component>(object);
          const ui_image_component* image = s.get_component<ui_image_component>(object);
          const ui_text_component* text = s.get_component<ui_text_component>(object);
          if (area != nullptr) {
            into.word(kOwnRectangle);
            into.add(area->anchor_min);
            into.add(area->anchor_max);
            into.add(area->offset_min);
            into.add(area->offset_max);
          }
          const bool placed = area != nullptr || in_rectangle;
          if (area != nullptr || (in_rectangle && (button != nullptr || image != nullptr || text != nullptr))) {
            ++elements;
          }

          /// the one tint it has now is all of a button that is drawn, and whether it
          ///  can be used is all that is asked of it at a point
          if (button != nullptr) {
            into.add(tint_of(*button, object->id, from.pointer));
            into.word(button->interactable ? 1 : 2);
          }

          if (image != nullptr && image->visible) {
            into.add(image->tint);
            if (image->texture_asset_id == 0) {
              into.word(0);
            } else {
              const opt<resource_handle> texture = from.textures ? from.textures(image->texture_asset_id) : std::nullopt;
              into.word(texture.has_value() ? texture->id : kWaiting);
            }
          }

          if (text != nullptr && text->visible) {
            const font* drawn_in = from.fonts ? from.fonts(text->font_asset_id) : nullptr;
            into.word(drawn_in != nullptr ? drawn_in->texture.id : kWaiting);
            into.word(XXH3_64bits(text->text.data(), text->text.size()));
            into.add(text->size);
            into.add(text->color);
            into.word((uint64_t{ static_cast<uint32_t>(text->align) } << 32) | (uint64_t{ static_cast<uint32_t>(text->vertical) } << 1) | (text->wrap ? 1u : 0u));
          }

          if (!child->children.empty()) {
            into.word(kDown);
            fold(s, child, placed, from, into, elements);
            into.word(kUp);
          }
        }
      }

      struct made_canvas {
        ostd::vector<canvas_vertex>& vertices;
        ostd::vector<canvas_batch>& batches;
        ostd::vector<placed_element>& elements;
        ostd::vector<placed_glyph>& glyphs;
      };

      /// the whole of a texture: left, top, right, bottom, its first row being its top
      constexpr glm::vec4 kWholeTexture{ 0.f, 0.f, 1.f, 1.f };

      /// two triangles over a rectangle, reading a part of a texture: the top corners
      ///  read from its top. a run goes on while the texture, and what kind it is, stay
      void quad(made_canvas& made, const rect& area, const glm::vec4& part, const glm::vec4& color, const resource_handle& texture, float distance_range) {
        if (area.empty() || color.a <= 0.f) {
          return;
        }

        if (made.batches.empty() || made.batches.back().texture.id != texture.id || made.batches.back().distance_range != distance_range) {
          made.batches.push_back({
            .texture = texture,
            .first_vertex = static_cast<uint32_t>(made.vertices.size()),
            .vertex_count = 0,
            .distance_range = distance_range,
          });
        }
        made.batches.back().vertex_count += 6;

        const canvas_vertex bottom_left{ .position = area.min, .uv = { part.x, part.w }, .color = color };
        const canvas_vertex bottom_right{ .position = { area.max.x, area.min.y }, .uv = { part.z, part.w }, .color = color };
        const canvas_vertex top_right{ .position = area.max, .uv = { part.z, part.y }, .color = color };
        const canvas_vertex top_left{ .position = { area.min.x, area.max.y }, .uv = { part.x, part.y }, .color = color };
        made.vertices.insert(made.vertices.end(), { bottom_left, bottom_right, top_right, bottom_left, top_right, top_left });
      }

      /// the picture drawn last in a rectangle, by the object that has the rectangle or
      ///  by one under it that uses it: what a button with no picture of its own tints
      struct drawn_picture {
        size_t first_vertex = 0;
        size_t vertex_count = 0;
      };

      /// the second walk, only for a canvas the first found changed: each rectangle from
      ///  its parent's, and what is drawn in it. an object with no rectangle of its own
      ///  uses the nearest above it: what it has is drawn and pressed there, as if the
      ///  object with the rectangle had it, and it hands the rectangle on to its
      ///  children. with none above it, it is not drawn: the canvas's own is what
      ///  rectangles are laid out in, and nothing is put over the whole of a canvas
      ///  for having been given no place
      void make(scene& s, const scene_tree::node* node, const rect& parent, bool in_rectangle, drawn_picture& parents_picture, const sources& from, made_canvas& made) {
        for (const scene_tree::node* child : node->children) {
          const scene_object* object = child->object;
          if (object == nullptr || !object->visible || !object->active || s.get_component<ui_canvas_component>(object) != nullptr) {
            continue;
          }

          const ui_rect_component* own = s.get_component<ui_rect_component>(object);
          const ui_button_component* button = s.get_component<ui_button_component>(object);
          const ui_image_component* image = s.get_component<ui_image_component>(object);
          const ui_text_component* text = s.get_component<ui_text_component>(object);
          const rect area = own != nullptr ? child_rect(parent, *own) : parent;
          const bool placed = own != nullptr || in_rectangle;
          drawn_picture own_picture = {};
          drawn_picture& picture = own != nullptr ? own_picture : parents_picture;
          if (!placed) {
            if (!child->children.empty()) {
              make(s, child, area, false, picture, from, made);
            }
            continue;
          }

          if (own != nullptr || button != nullptr || image != nullptr || text != nullptr) {
            made.elements.push_back({ .object = object->id, .area = area, .button = button != nullptr && button->interactable });
          }

          if (image != nullptr && image->visible) {
            const glm::vec4 tint = button != nullptr ? image->tint * tint_of(*button, object->id, from.pointer) : image->tint;
            const size_t before = made.vertices.size();
            if (image->texture_asset_id == 0) {
              quad(made, area, kWholeTexture, tint, {}, 0.f);
            } else if (const opt<resource_handle> texture = from.textures ? from.textures(image->texture_asset_id) : std::nullopt; texture.has_value()) {
              quad(made, area, kWholeTexture, tint, *texture, 0.f);
            }
            if (made.vertices.size() > before) {
              picture = { .first_vertex = before, .vertex_count = made.vertices.size() - before };
            }
          } else if (button != nullptr && picture.vertex_count > 0) {
            /// a button with no picture of its own is seen on the one under it
            const glm::vec4& tint = tint_of(*button, object->id, from.pointer);
            for (size_t i = picture.first_vertex; i < picture.first_vertex + picture.vertex_count; ++i) {
              made.vertices[i].color *= tint;
            }
          }

          /// over the picture of the same rectangle, which is then what it is written on
          if (text != nullptr && text->visible && !text->text.empty() && !area.empty()) {
            if (const font* drawn_in = from.fonts ? from.fonts(text->font_asset_id) : nullptr; drawn_in != nullptr) {
              made.glyphs.clear();
              lay_out_text(drawn_in->table, text->text,
                           { .area_min = area.min, .area_max = area.max, .size = text->size, .align = text->align, .vertical = text->vertical, .wrap = text->wrap },
                           made.glyphs);
              for (const placed_glyph& glyph : made.glyphs) {
                const rect drawn{ .min = { glyph.plane.x, glyph.plane.y }, .max = { glyph.plane.z, glyph.plane.w } };
                quad(made, drawn, glyph.uv, text->color, drawn_in->texture, drawn_in->table.distance_range);
              }
            }
          }

          if (!child->children.empty()) {
            make(s, child, area, true, picture, from, made);
          }
        }
      }

    }  // namespace

    std::span<const canvas_draw> scene_canvases::update(scene& s, const glm::vec2& view_size, const texture_lookup& textures, const font_lookup& fonts, const opt<eye>& seen_from) {
      PROFILE_SECTION("scene_canvases::update");
      const sources from{ .textures = textures, .fonts = fonts, .pointer = pointer_now };
      last_view_size = view_size;
      last_eye = seen_from;
      /// what the canvases of the screen are all taken to be at, in a view that shows
      ///  them in the world
      const glm::vec3 screen_at = seen_from.has_value() ? seen_from->position + seen_from->forward * shown_distance(*seen_from) : glm::vec3{ 0.f };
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
        if (object == nullptr || !object->visible_in_scene || !object->active_in_scene || !canvas.visible || canvas.space >= canvas_space::NUM_CANVAS_SPACES) {
          return;
        }
        const bool in_world = canvas.space == canvas_space::WORLD;
        const scene_tree::node* node = s.node_of(object);
        if (node == nullptr) {
          return;
        }

        const rect whole = canvas_rect(canvas, view_size);
        folded hash;
        hash.add(whole.max);
        size_t elements = 0;
        fold(s, node, false, from, hash, elements);

        /// where it is makes none of its triangles: a canvas that only moves is not
        ///  made again
        kept_canvas& canvas_kept = kept[object->id];
        canvas_kept.seen = updates;
        canvas_kept.placed = canvas;
        canvas_kept.whole = whole;
        canvas_kept.place = !in_world ? canvas_place::SCREEN : canvas.layer == canvas_layer::IN_WORLD ? canvas_place::IN_WORLD :
                                                                                                        canvas_place::WORLD_UI;
        canvas_kept.to_world = in_world ? world_canvas_to_world(canvas, s.get_world_transform(object->id)) : screen_canvas_to_world(canvas, view_size, seen_from);
        ++last_counts.canvases;
        last_counts.elements += elements;

        if (!canvas_kept.made || canvas_kept.hash != hash.value) {
          PROFILE_SECTION("scene_canvases::update--make");
          const auto making = std::chrono::steady_clock::now();
          canvas_kept.vertices.clear();
          canvas_kept.batches.clear();
          canvas_kept.elements.clear();
          made_canvas made{ .vertices = canvas_kept.vertices, .batches = canvas_kept.batches, .elements = canvas_kept.elements, .glyphs = glyphs };
          drawn_picture canvas_picture = {};
          make(s, node, whole, false, canvas_picture, from, made);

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
            .place = canvas_kept.place,
            .to_clip = in_world ? glm::mat4{ 1.f } : canvas_to_clip(canvas, view_size),
            .to_world = canvas_kept.to_world,
            .at = in_world ? glm::vec3{ canvas_kept.to_world * glm::vec4{ whole.max * 0.5f, 0.f, 1.f } } : screen_at,
            .vertices = canvas_kept.vertices,
            .batches = canvas_kept.batches,
          },
        });
      });

      /// a canvas that is gone, or hidden, gives up what was kept for it
      if (kept.size() != drawn.size()) {
        std::erase_if(kept, [this](const auto& entry) -> bool { return entry.second.seen != updates; });
      }

      /// those of the world first, the things of it before its UI, and those of the
      ///  screen over them all. then by their number, and by their object for the same
      ///  number: an object made later is over one made earlier
      std::ranges::sort(drawn, [](const drawn_canvas& a, const drawn_canvas& b) -> bool {
        if (a.draw.place != b.draw.place) {
          return a.draw.place > b.draw.place;
        }
        return a.order != b.order ? a.order < b.order : a.draw.id < b.draw.id;
      });
      order.clear();
      for (const drawn_canvas& canvas : drawn) {
        frame.push_back(canvas.draw);
        order.push_back(canvas.draw.id);
      }

      last_counts.update_ms = milliseconds_since(began);
      return frame;
    }

    const pointed& scene_canvases::point(const opt<pointer>& at) {
      PROFILE_SECTION("scene_canvases::point");
      const auto began = std::chrono::steady_clock::now();
      pointer_now.clicked = 0;
      pointer_now.cancelled = false;
      if (!at.has_value() || order.empty()) {
        pointer_now.hovered = 0;
        hovered_before = 0;
        /// a press the submit key holds is not the pointer's to let go
        if (!pointer_now.held_by_key) {
          pointer_now.pressed = 0;
        }
        pointer_was_down = at.has_value() && at->down;
        last_counts.point_ms = milliseconds_since(began);
        return pointer_now;
      }

      const opt<found_element> button = under(at->position, true);
      const natural_t on = button.has_value() ? button->element.object : 0;

      pointer_now.hovered = on;
      /// coming over a button gives it the focus, and the pointer is then what is in use
      if (on != 0 && on != hovered_before) {
        pointer_now.focused = on;
        pointer_now.focus_shown = false;
      }
      hovered_before = on;

      if (pointer_now.held_by_key) {
        /// the submit key holds a button: the pointer's own button waits its turn
      } else if (at->down && !pointer_was_down) {
        pointer_now.pressed = on;
        pointer_now.focused = on;
        pointer_now.focus_shown = false;
      } else if (!at->down && pointer_was_down) {
        pointer_now.clicked = pointer_now.pressed != 0 && pointer_now.pressed == on ? on : 0;
        pointer_now.pressed = 0;
      } else if (!at->down) {
        pointer_now.pressed = 0;
      }
      pointer_was_down = at->down;
      last_counts.point_ms = milliseconds_since(began);
      return pointer_now;
    }

    namespace {

      /// the element drawn last at a point of a canvas: the one on top there
      const placed_element* top_element(const ostd::vector<placed_element>& elements, const glm::vec2& point, bool buttons_only) {
        for (auto element = elements.rbegin(); element != elements.rend(); ++element) {
          if ((element->button || !buttons_only) && element->area.contains(point)) {
            return &*element;
          }
        }
        return nullptr;
      }

    }  // namespace

    opt<canvas_hit> scene_canvases::in_canvas(const kept_canvas& canvas, const glm::vec2& picture_point) const {
      if (canvas.place == canvas_place::SCREEN) {
        return canvas_hit{ .point = view_to_canvas(canvas.placed, last_view_size, { picture_point.x, last_view_size.y - picture_point.y }), .distance = 0.f };
      }
      if (!last_eye.has_value()) {
        return std::nullopt;
      }
      return ray_to_canvas(canvas.to_world, eye_ray(*last_eye, last_view_size, picture_point));
    }

    opt<found_element> scene_canvases::under(const glm::vec2& picture_point, bool buttons_only) const {
      /// from the top: the canvases of the screen, the one drawn last first; then the UI
      ///  in the world and then the things of it, of each the nearest. what has nothing
      ///  at the point lets it through to what is under
      opt<found_element> found = std::nullopt;
      canvas_place found_place = canvas_place::SCREEN;
      float found_distance = 0.f;
      for (auto canvas = order.rbegin(); canvas != order.rend(); ++canvas) {
        const auto itr = kept.find(*canvas);
        if (itr == kept.end()) {
          continue;
        }
        const kept_canvas& here = itr->second;
        if (found.has_value() && (found_place == canvas_place::SCREEN || here.place != found_place)) {
          break;
        }
        const opt<canvas_hit> hit = in_canvas(here, picture_point);
        if (!hit.has_value() || (found.has_value() && hit->distance >= found_distance)) {
          continue;
        }
        if (const placed_element* element = top_element(here.elements, hit->point, buttons_only); element != nullptr) {
          found = found_element{ .canvas = *canvas, .element = *element };
          found_place = here.place;
          found_distance = hit->distance;
        }
      }
      return found;
    }

    opt<found_element> scene_canvases::element_at(const glm::vec2& picture_point) const {
      return under(picture_point, false);
    }

    opt<met_element> scene_canvases::element_on(const ray& r) const {
      /// the canvases of the screen lie in one plane here: the one drawn last is asked
      ///  first, and one no nearer than it does not take its place
      opt<met_element> met = std::nullopt;
      for (auto canvas = order.rbegin(); canvas != order.rend(); ++canvas) {
        const auto itr = kept.find(*canvas);
        if (itr == kept.end()) {
          continue;
        }
        const opt<canvas_hit> hit = ray_to_canvas(itr->second.to_world, r);
        if (!hit.has_value() || (met.has_value() && hit->distance >= met->distance * 0.9999f)) {
          continue;
        }
        if (const placed_element* element = top_element(itr->second.elements, hit->point, false); element != nullptr) {
          met = met_element{ .found = { .canvas = *canvas, .element = *element }, .distance = hit->distance };
        }
      }
      return met;
    }

    opt<glm::mat4> scene_canvases::to_world(natural_t canvas) const {
      const auto itr = kept.find(canvas);
      if (itr == kept.end() || !std::ranges::contains(order, canvas)) {
        return std::nullopt;
      }
      return itr->second.to_world;
    }

    opt<rect> scene_canvases::area_of(natural_t canvas) const {
      const auto itr = kept.find(canvas);
      if (itr == kept.end() || !std::ranges::contains(order, canvas)) {
        return std::nullopt;
      }
      return itr->second.whole;
    }

    opt<found_element> scene_canvases::find_element(natural_t object) const {
      for (const natural_t canvas : order) {
        const auto itr = kept.find(canvas);
        if (itr == kept.end()) {
          continue;
        }
        const auto element = std::ranges::find(itr->second.elements, object, &placed_element::object);
        if (element != itr->second.elements.end()) {
          return found_element{ .canvas = canvas, .element = *element };
        }
      }
      return std::nullopt;
    }

    opt<glm::vec2> scene_canvases::to_canvas(natural_t canvas, const glm::vec2& picture_point) const {
      const auto itr = kept.find(canvas);
      if (itr == kept.end() || !std::ranges::contains(order, canvas)) {
        return std::nullopt;
      }
      const opt<canvas_hit> hit = in_canvas(itr->second, picture_point);
      return hit.has_value() ? opt<glm::vec2>{ hit->point } : std::nullopt;
    }

    opt<glm::vec2> scene_canvases::to_picture(natural_t canvas, const glm::vec2& canvas_point) const {
      const auto itr = kept.find(canvas);
      if (itr == kept.end() || !std::ranges::contains(order, canvas)) {
        return std::nullopt;
      }
      if (itr->second.place != canvas_place::SCREEN) {
        if (!last_eye.has_value()) {
          return std::nullopt;
        }
        /// behind where the picture is seen from it is nowhere in the picture
        const glm::vec4 clip = eye_to_clip(*last_eye, last_view_size) * itr->second.to_world * glm::vec4{ canvas_point, 0.f, 1.f };
        if (clip.w <= 0.f) {
          return std::nullopt;
        }
        return glm::vec2{ (clip.x / clip.w * 0.5f + 0.5f) * last_view_size.x, (0.5f - clip.y / clip.w * 0.5f) * last_view_size.y };
      }
      const glm::vec2 from_bottom_left = canvas_point * unit_in_pixels(itr->second.placed, last_view_size) + itr->second.placed.position * last_view_size;
      return glm::vec2{ from_bottom_left.x, last_view_size.y - from_bottom_left.y };
    }

    bool scene_canvases::is_button(natural_t object) const {
      const opt<found_element> found = object != 0 ? find_element(object) : std::nullopt;
      return found.has_value() && found->element.button;
    }

    natural_t scene_canvases::first_button(scene& s) const {
      /// the tree is walked only here, when a first focus is asked for, and not each frame
      const auto walk = [&](const auto& self, const scene_tree::node* node) -> natural_t {
        if (node == nullptr) {
          return 0;
        }
        for (const scene_tree::node* child : node->children) {
          if (child->object == nullptr) {
            continue;
          }
          if (const auto itr = kept.find(child->object->id); itr != kept.end() && std::ranges::contains(order, child->object->id)) {
            const auto button = std::ranges::find(itr->second.elements, true, &placed_element::button);
            if (button != itr->second.elements.end()) {
              return button->object;
            }
          }
          if (const natural_t found = self(self, child); found != 0) {
            return found;
          }
        }
        return 0;
      };
      return walk(walk, s.node_of(&s.root_object()));
    }

    natural_t scene_canvases::button_towards(natural_t from, nav_direction way) const {
      const opt<found_element> start = find_element(from);
      if (!start.has_value() || way == nav_direction::NONE) {
        return 0;
      }
      /// in the picture, where every canvas is, x right and y down
      const auto middle_of = [this](natural_t canvas, const rect& area) -> opt<glm::vec2> {
        return to_picture(canvas, (area.min + area.max) * 0.5f);
      };
      const opt<glm::vec2> here = middle_of(start->canvas, start->element.area);
      if (!here.has_value()) {
        return 0;
      }
      glm::vec2 along{ 0.f, 0.f };
      switch (way) {
        case nav_direction::LEFT: along = { -1.f, 0.f }; break;
        case nav_direction::RIGHT: along = { 1.f, 0.f }; break;
        case nav_direction::UP: along = { 0.f, -1.f }; break;
        case nav_direction::DOWN: along = { 0.f, 1.f }; break;
        default: break;
      }

      /// the nearest that way, where being off to the side counts for twice as much as
      ///  being far: the button straight ahead is taken before a nearer one askew
      constexpr float kAside = 2.f;
      constexpr float kAhead = 0.5f;
      natural_t best = 0;
      float best_cost = 0.f;
      for (const natural_t canvas : order) {
        const auto itr = kept.find(canvas);
        if (itr == kept.end()) {
          continue;
        }
        for (const placed_element& element : itr->second.elements) {
          if (!element.button || element.object == from) {
            continue;
          }
          const opt<glm::vec2> there = middle_of(canvas, element.area);
          if (!there.has_value()) {
            continue;
          }
          const glm::vec2 to = *there - *here;
          const float ahead = glm::dot(to, along);
          if (ahead <= kAhead) {
            continue;
          }
          const float aside = std::abs(to.x * along.y - to.y * along.x);
          const float cost = ahead + kAside * aside;
          if (best == 0 || cost < best_cost) {
            best = element.object;
            best_cost = cost;
          }
        }
      }
      return best;
    }

    const pointed& scene_canvases::navigate(scene& s, const navigation& in) {
      PROFILE_SECTION("scene_canvases::navigate");
      /// a button that is gone, hidden or turned off has neither the focus nor a press
      if (pointer_now.focused != 0 && !is_button(pointer_now.focused)) {
        pointer_now.focused = 0;
      }
      if (pointer_now.held_by_key && (pointer_now.pressed == 0 || pointer_now.pressed != pointer_now.focused)) {
        pointer_now.pressed = 0;
        pointer_now.held_by_key = false;
      }

      pointer_now.cancelled = in.cancel;
      if (in.cancel) {
        pointer_now.focus_shown = true;
      }

      if (in.move != nav_direction::NONE) {
        pointer_now.focus_shown = true;
        if (pointer_now.focused == 0) {
          pointer_now.focused = first_button(s);
        } else if (const natural_t next = button_towards(pointer_now.focused, in.move); next != 0) {
          pointer_now.focused = next;
        }
        /// a press does not go with the focus: moved off its button, it is let go of
        if (pointer_now.held_by_key && pointer_now.pressed != pointer_now.focused) {
          pointer_now.pressed = 0;
          pointer_now.held_by_key = false;
        }
      }

      if (in.submit && !submit_was_down) {
        pointer_now.focus_shown = true;
        if (pointer_now.focused == 0) {
          pointer_now.focused = first_button(s);
        } else if (pointer_now.pressed == 0) {
          pointer_now.pressed = pointer_now.focused;
          pointer_now.held_by_key = true;
        }
      } else if (!in.submit && submit_was_down && pointer_now.held_by_key) {
        pointer_now.clicked = pointer_now.pressed == pointer_now.focused ? pointer_now.pressed : 0;
        pointer_now.pressed = 0;
        pointer_now.held_by_key = false;
      }
      submit_was_down = in.submit;
      return pointer_now;
    }

    void scene_canvases::focus(natural_t button) {
      if (button == 0 || is_button(button)) {
        pointer_now.focused = button;
        pointer_now.focus_shown = button != 0;
      }
    }

    void scene_canvases::reset_pointer() {
      pointer_now = {};
      pointer_was_down = false;
      submit_was_down = false;
      hovered_before = 0;
    }

    nav_direction navigation_repeat::step(nav_direction now, double dt) {
      if (now == nav_direction::NONE) {
        held = nav_direction::NONE;
        return nav_direction::NONE;
      }
      if (now != held) {
        held = now;
        left = kWait;
        return now;
      }
      left -= dt;
      if (left > 0.0) {
        return nav_direction::NONE;
      }
      /// one step however long the frame was: a slow frame does not run the focus away
      left = kEvery;
      return now;
    }

    void changes_between(const pointed& before, const pointed& after, ostd::vector<button_change>& out) {
      const auto moved = [&out](natural_t was, natural_t is, button_event left, button_event came) {
        if (was == is) {
          return;
        }
        if (was != 0) {
          out.push_back({ .what = left, .button = was });
        }
        if (is != 0) {
          out.push_back({ .what = came, .button = is });
        }
      };
      moved(before.hovered, after.hovered, button_event::UNHOVERED, button_event::HOVERED);
      moved(before.focused, after.focused, button_event::UNFOCUSED, button_event::FOCUSED);
      moved(before.pressed, after.pressed, button_event::RELEASED, button_event::PRESSED);
      if (after.clicked != 0) {
        out.push_back({ .what = button_event::CLICKED, .button = after.clicked });
      }
      if (after.cancelled) {
        out.push_back({ .what = button_event::CANCELLED, .button = after.focused });
      }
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
      order.clear();
      reset_pointer();
      last_counts = {};
    }

  }  // namespace gui
}  // namespace other
