/**
 * \file tests/scene/game_ui_tests.cpp
 *
 * game UI with no GPU: where a canvas is in a view and what a unit is inside it, a
 * rectangle from its parent's, what is made of a canvas for the renderer and in what
 * order, that a canvas nothing changed in is not made again, a text laid out into its
 * canvas in its font, and the components through a scene's two file forms
 **/
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include "serialization/scene_serializer.hpp"

#include "object/ui_button_component.hpp"
#include "object/ui_canvas_component.hpp"
#include "object/ui_image_component.hpp"
#include "object/ui_rect_component.hpp"
#include "object/ui_text_component.hpp"
#include "scene/scene.hpp"

#include "asset/asset.hpp"
#include "gui/gui_layout.hpp"
#include "gui/scene_canvases.hpp"
#include "other_test.hpp"

namespace other {

  class game_ui_tests : public other_test {
   protected:
    bool script_and_physics() const override { return true; }

    /// a canvas the size of the view with a reference height of 100, so that a view 200
    ///  high makes a unit two pixels
    static scene_object& make_canvas(scene& s, const std::string& name = "Canvas") {
      scene_object& object = s.create_object(name);
      ui_canvas_component canvas = {};
      canvas.reference_height = 100.f;
      s.add_component<ui_canvas_component>(&object, std::move(canvas));
      return object;
    }

    static scene_object& make_element(scene& s, const std::string& name, scene_object& parent, const ui_rect_component& area) {
      scene_object& object = s.create_object(name, &parent);
      s.add_component<ui_rect_component>(&object, ui_rect_component{ area });
      return object;
    }

    static ui_rect_component box(float left, float bottom, float right, float top) {
      return { .anchor_min = { 0.f, 0.f }, .anchor_max = { 0.f, 0.f }, .offset_min = { left, bottom }, .offset_max = { right, top } };
    }

    static void add_image(scene& s, scene_object& object, const glm::vec4& tint, natural_t texture = 0) {
      s.add_component<ui_image_component>(&object, ui_image_component{ .texture_asset_id = texture, .tint = tint });
    }

    /// texture assets 7 and 8 are loaded, 9 is named and not there yet
    static gui::texture_lookup textures(bool nine_is_loaded = false) {
      return [nine_is_loaded](natural_t id) -> opt<resource_handle> {
        if (id == 7 || id == 8 || (id == 9 && nine_is_loaded)) {
          return resource_handle{ 100 + id, resource_type::TEXTURE };
        }
        return std::nullopt;
      };
    }

    /// a font nobody made: an 'A', a 'B' and a space, each half an em wide, the letters
    ///  one em high from the baseline, with an A and a B a tenth of an em closer
    static font plain_font(natural_t texture) {
      font made;
      made.texture = { texture, resource_type::TEXTURE };
      made.table.glyph_size = 32;
      made.table.distance_range = 4.f;
      made.table.line_height = 1.2f;
      made.table.ascender = 1.f;
      made.table.descender = -0.2f;
      made.table.glyphs.push_back({ .character = ' ', .advance = 0.5f });
      made.table.glyphs.push_back({ .character = 'A', .advance = 0.5f, .plane = { 0.f, 0.f, 0.5f, 1.f }, .uv = { 0.1f, 0.2f, 0.3f, 0.4f } });
      made.table.glyphs.push_back({ .character = 'B', .advance = 0.5f, .plane = { 0.f, 0.f, 0.5f, 1.f }, .uv = { 0.5f, 0.6f, 0.7f, 0.8f } });
      made.table.pairs.push_back({ .first = 'A', .second = 'B', .advance = -0.1f });
      return made;
    }

    /// font asset 5 has texture 605, and a text that names none is in the engine's, with
    ///  texture 600. neither is there while the fonts are not ready
    static gui::font_lookup fonts(bool ready = true) {
      return [ready](natural_t id) -> const font* {
        static const font engines = plain_font(600);
        static const font projects = plain_font(605);
        if (!ready) {
          return nullptr;
        }
        return id == 0 ? &engines : id == 5 ? &projects :
                                              nullptr;
      };
    }

    static ui_text_component& add_text(scene& s, scene_object& object, const std::string& string, natural_t font_asset = 5) {
      s.add_component<ui_text_component>(&object, ui_text_component{ .text = string, .font_asset_id = font_asset, .size = 10.f, .color = { 1.f, 0.f, 0.f, 1.f } });
      return *s.get_component<ui_text_component>(&object);
    }

    static ui_button_component& add_button(scene& s, scene_object& object) {
      s.add_component<ui_button_component>(&object, ui_button_component{});
      return *s.get_component<ui_button_component>(&object);
    }

    /// the pointer at a point of the canvas, which is in units from its bottom left. in
    ///  the view of these tests a unit is two pixels, and a pointer counts from the top
    static gui::pointer pointer_at(float x, float y, bool down = false) {
      return { .position = { x * 2.f, kView.y - y * 2.f }, .down = down };
    }

    /// a button of 20 by 10 units with its bottom left at a place of its canvas
    static scene_object& make_button(scene& s, const std::string& name, scene_object& canvas, float left, float bottom) {
      scene_object& object = make_element(s, name, canvas, box(left, bottom, left + 20.f, bottom + 10.f));
      add_image(s, object, glm::vec4(1.f));
      add_button(s, object);
      return object;
    }

    static gui::navigation step(gui::nav_direction way) {
      return { .move = way };
    }

    /// a canvas in the world of 4 by 2 of the world's units, 100 of its own units high:
    ///  a unit of it is a fiftieth of a unit of the world, and it is 200 by 100
    static scene_object& make_world_canvas(scene& s, const std::string& name, const glm::vec3& at, canvas_layer layer = canvas_layer::GAME_UI) {
      scene_object& object = s.create_object(name);
      ui_canvas_component canvas = {};
      canvas.space = canvas_space::WORLD;
      canvas.size = { 4.f, 2.f };
      canvas.reference_height = 100.f;
      canvas.layer = layer;
      s.add_component<ui_canvas_component>(&object, std::move(canvas));
      s.set_transform(&object, transform{ at });
      return object;
    }

    /// ten in front of the world's origin, looking at it: x is to the right and y is up
    static gui::eye eye_at_ten() {
      return { .position = { 0.f, 0.f, 10.f }, .forward = { 0.f, 0.f, -1.f }, .up = { 0.f, 1.f, 0.f }, .fov = 60.f, .near_plane = 0.1f, .far_plane = 100.f };
    }

    /// where the eye's picture has a point of the world, in its pixels from its top left
    static glm::vec2 picture_of(const gui::eye& from, const glm::vec3& point) {
      const glm::vec4 clip = gui::eye_to_clip(from, kView) * glm::vec4{ point, 1.f };
      return { (clip.x / clip.w * 0.5f + 0.5f) * kView.x, (0.5f - clip.y / clip.w * 0.5f) * kView.y };
    }

    static glm::vec3 placed_by(const glm::mat4& to_world, float x, float y) {
      return glm::vec3{ to_world * glm::vec4{ x, y, 0.f, 1.f } };
    }

    static void expect_near(const glm::vec3& found, const glm::vec3& wanted, const std::string_view what, float within = 1e-3f) {
      EXPECT_NEAR(found.x, wanted.x, within) << what;
      EXPECT_NEAR(found.y, wanted.y, within) << what;
      EXPECT_NEAR(found.z, wanted.z, within) << what;
    }

    static constexpr glm::vec2 kView{ 400.f, 200.f };
  };

  TEST_F(game_ui_tests, a_unit_is_the_views_height_over_the_canvas_reference_height) {
    ui_canvas_component canvas = {};
    canvas.reference_height = 100.f;
    EXPECT_FLOAT_EQ(gui::unit_in_pixels(canvas, { 400.f, 200.f }), 2.f);
    /// the same in a view twice the size, and in one of another shape
    EXPECT_FLOAT_EQ(gui::unit_in_pixels(canvas, { 800.f, 400.f }), 4.f);
    EXPECT_FLOAT_EQ(gui::unit_in_pixels(canvas, { 123.f, 200.f }), 2.f);

    /// 0 is pixels, and so is a view with no height
    canvas.reference_height = 0.f;
    EXPECT_FLOAT_EQ(gui::unit_in_pixels(canvas, { 400.f, 200.f }), 1.f);
    canvas.reference_height = 100.f;
    EXPECT_FLOAT_EQ(gui::unit_in_pixels(canvas, { 400.f, 0.f }), 1.f);
  }

  TEST_F(game_ui_tests, a_canvas_is_a_share_of_the_view_from_its_bottom_left_corner) {
    ui_canvas_component canvas = {};
    canvas.reference_height = 100.f;
    /// the whole view: 400 by 200 pixels at two pixels a unit
    EXPECT_EQ(gui::canvas_rect(canvas, kView), (gui::rect{ { 0.f, 0.f }, { 200.f, 100.f } }));
    /// the same share of a view twice the size is the same in units
    EXPECT_EQ(gui::canvas_rect(canvas, kView * 2.f), (gui::rect{ { 0.f, 0.f }, { 200.f, 100.f } }));

    /// the right 30 hundredths of the view, full height
    canvas.size = { 0.3f, 1.f };
    canvas.position = { 0.7f, 0.f };
    const gui::rect panel = gui::canvas_rect(canvas, kView);
    EXPECT_FLOAT_EQ(panel.max.x, 60.f);
    EXPECT_FLOAT_EQ(panel.max.y, 100.f);

    /// its corners in the picture, which is from -1 to 1 each way: 0.7 across is 0.4,
    ///  and its far corner is the picture's
    const glm::mat4 to_clip = gui::canvas_to_clip(canvas, kView);
    const glm::vec4 bottom_left = to_clip * glm::vec4(panel.min, 0.f, 1.f);
    const glm::vec4 top_right = to_clip * glm::vec4(panel.max, 0.f, 1.f);
    EXPECT_NEAR(bottom_left.x, 0.4f, 1e-5f);
    EXPECT_NEAR(bottom_left.y, -1.f, 1e-5f);
    EXPECT_NEAR(top_right.x, 1.f, 1e-5f);
    EXPECT_NEAR(top_right.y, 1.f, 1e-5f);

    /// and a point of the view is the point of the canvas it is over: the view's middle
    ///  right is the panel's middle right
    const glm::vec2 on_canvas = gui::view_to_canvas(canvas, kView, { 400.f, 100.f });
    EXPECT_NEAR(on_canvas.x, 60.f, 1e-4f);
    EXPECT_NEAR(on_canvas.y, 50.f, 1e-4f);
    /// a point left of the canvas is left of it
    EXPECT_LT(gui::view_to_canvas(canvas, kView, { 100.f, 100.f }).x, 0.f);
  }

  TEST_F(game_ui_tests, a_rectangle_is_laid_out_from_its_parents_by_anchors_and_offsets) {
    const gui::rect parent{ { 10.f, 20.f }, { 110.f, 70.f } };

    /// as it stands it fills its parent
    EXPECT_EQ(gui::child_rect(parent, ui_rect_component{}), parent);

    /// both anchors at one point: a fixed size that keeps its place, here 20 by 10 at
    ///  the parent's top right corner
    const ui_rect_component corner{ .anchor_min = { 1.f, 1.f }, .anchor_max = { 1.f, 1.f }, .offset_min = { -20.f, -10.f }, .offset_max = { 0.f, 0.f } };
    EXPECT_EQ(gui::child_rect(parent, corner), (gui::rect{ { 90.f, 60.f }, { 110.f, 70.f } }));

    /// anchors apart: it stretches with its parent, 5 in from every side
    const ui_rect_component inset{ .offset_min = { 5.f, 5.f }, .offset_max = { -5.f, -5.f } };
    EXPECT_EQ(gui::child_rect(parent, inset), (gui::rect{ { 15.f, 25.f }, { 105.f, 65.f } }));
    const gui::rect wider{ { 10.f, 20.f }, { 210.f, 70.f } };
    EXPECT_EQ(gui::child_rect(wider, inset), (gui::rect{ { 15.f, 25.f }, { 205.f, 65.f } }));

    /// the left half
    const ui_rect_component half{ .anchor_max = { 0.5f, 1.f } };
    EXPECT_EQ(gui::child_rect(parent, half), (gui::rect{ { 10.f, 20.f }, { 60.f, 70.f } }));

    EXPECT_TRUE(gui::rect{}.empty());
    EXPECT_TRUE((gui::rect{ { 5.f, 5.f }, { 1.f, 9.f } }).empty());
    EXPECT_TRUE(parent.contains({ 10.f, 20.f }));
    EXPECT_FALSE(parent.contains({ 110.f, 70.f }));
  }

  TEST_F(game_ui_tests, a_canvas_is_made_into_two_triangles_an_image_in_the_order_of_the_tree) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& back = make_element(s, "Back", canvas, box(10.f, 10.f, 110.f, 60.f));
    add_image(s, back, { 1.f, 0.f, 0.f, 1.f });
    /// a child is laid out in its parent's rectangle and drawn after it
    scene_object& badge = make_element(s, "Badge", back, box(5.f, 5.f, 25.f, 15.f));
    add_image(s, badge, { 0.f, 1.f, 0.f, 0.5f });
    scene_object& front = make_element(s, "Front", canvas, box(50.f, 0.f, 70.f, 100.f));
    add_image(s, front, { 0.f, 0.f, 1.f, 1.f });

    const std::span<const canvas_draw> drawn = s.canvases().update(s, kView, textures());
    ASSERT_EQ(drawn.size(), 1u);
    const canvas_draw& made = drawn[0];
    EXPECT_EQ(made.id, canvas.id);
    ASSERT_EQ(made.vertices.size(), 18u);
    /// none has a texture: one run, one draw
    ASSERT_EQ(made.batches.size(), 1u);
    EXPECT_EQ(made.batches[0].texture.id, 0u);
    EXPECT_EQ(made.batches[0].first_vertex, 0u);
    EXPECT_EQ(made.batches[0].vertex_count, 18u);

    /// the back, then its badge inside it, then the front: later is over earlier
    EXPECT_EQ(made.vertices[0].position, glm::vec2(10.f, 10.f));
    EXPECT_EQ(made.vertices[2].position, glm::vec2(110.f, 60.f));
    EXPECT_EQ(made.vertices[0].color, glm::vec4(1.f, 0.f, 0.f, 1.f));
    EXPECT_EQ(made.vertices[6].position, glm::vec2(15.f, 15.f));
    EXPECT_EQ(made.vertices[8].position, glm::vec2(35.f, 25.f));
    EXPECT_EQ(made.vertices[6].color, glm::vec4(0.f, 1.f, 0.f, 0.5f));
    EXPECT_EQ(made.vertices[12].position, glm::vec2(50.f, 0.f));
    EXPECT_EQ(made.vertices[12].color, glm::vec4(0.f, 0.f, 1.f, 1.f));

    /// a picture's top is the top of its texture
    EXPECT_EQ(made.vertices[0].uv, glm::vec2(0.f, 1.f));
    EXPECT_EQ(made.vertices[2].uv, glm::vec2(1.f, 0.f));

    /// and where each element was put, for whoever asks what is at a point
    const std::span<const gui::placed_element> placed = s.canvases().elements_of(canvas.id);
    ASSERT_EQ(placed.size(), 3u);
    EXPECT_EQ(placed[0].object, back.id);
    EXPECT_EQ(placed[1].object, badge.id);
    EXPECT_EQ(placed[1].area, (gui::rect{ { 15.f, 15.f }, { 35.f, 25.f } }));
    EXPECT_EQ(placed[2].object, front.id);
    EXPECT_TRUE(s.canvases().elements_of(back.id).empty());
  }

  TEST_F(game_ui_tests, a_run_of_elements_that_share_a_texture_is_one_draw) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    const auto image = [&](const std::string& name, float left, natural_t texture) {
      scene_object& object = make_element(s, name, canvas, box(left, 0.f, left + 10.f, 10.f));
      add_image(s, object, glm::vec4(1.f), texture);
    };
    image("A", 0.f, 7);
    image("B", 10.f, 7);
    image("C", 20.f, 0);
    image("D", 30.f, 8);
    image("E", 40.f, 8);
    image("F", 50.f, 7);

    const std::span<const canvas_draw> drawn = s.canvases().update(s, kView, textures());
    ASSERT_EQ(drawn.size(), 1u);
    const std::span<const canvas_batch> runs = drawn[0].batches;
    /// two of texture 7, one plain, two of texture 8, one more of 7: four runs. the last
    ///  cannot join the first, since what is between them is drawn between them
    ASSERT_EQ(runs.size(), 4u);
    EXPECT_EQ(runs[0].texture.id, 107u);
    EXPECT_EQ(runs[0].vertex_count, 12u);
    EXPECT_EQ(runs[1].texture.id, 0u);
    EXPECT_EQ(runs[1].first_vertex, 12u);
    EXPECT_EQ(runs[1].vertex_count, 6u);
    EXPECT_EQ(runs[2].texture.id, 108u);
    EXPECT_EQ(runs[2].vertex_count, 12u);
    EXPECT_EQ(runs[3].texture.id, 107u);
    EXPECT_EQ(runs[3].first_vertex, 30u);
    EXPECT_EQ(runs[3].vertex_count, 6u);
  }

  TEST_F(game_ui_tests, a_canvas_nothing_changed_in_is_not_made_again) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& panel = make_element(s, "Panel", canvas, box(0.f, 0.f, 50.f, 50.f));
    add_image(s, panel, glm::vec4(1.f));
    scene_object& waiting = make_element(s, "Waiting", canvas, box(50.f, 0.f, 60.f, 10.f));
    add_image(s, waiting, glm::vec4(1.f), 9);
    gui::scene_canvases& canvases = s.canvases();

    const uint64_t first = canvases.update(s, kView, textures())[0].revision;
    EXPECT_EQ(canvases.counts().made_again, 1u);
    EXPECT_EQ(canvases.counts().canvases, 1u);
    EXPECT_EQ(canvases.counts().elements, 2u);
    /// a texture that is named and not loaded is not drawn
    EXPECT_EQ(canvases.update(s, kView, textures())[0].vertices.size(), 6u);

    /// nothing changed: the same triangles, kept, and nothing made
    for (int32_t i = 0; i < 3; ++i) {
      const std::span<const canvas_draw> drawn = canvases.update(s, kView, textures());
      EXPECT_EQ(drawn[0].revision, first);
      EXPECT_EQ(canvases.counts().made_again, 0u);
    }
    EXPECT_EQ(canvases.counts().made_in_all, 1u);

    /// a view of another size and the same shape has the same canvas in units
    EXPECT_EQ(canvases.update(s, kView * 3.f, textures())[0].revision, first);
    /// a view of another shape has not
    uint64_t now = canvases.update(s, { 500.f, 200.f }, textures())[0].revision;
    EXPECT_NE(now, first);
    uint64_t before = canvases.update(s, kView, textures())[0].revision;

    /// each of these is a change, and is seen by the one walk
    s.get_component<ui_rect_component>(&panel)->offset_max.x = 55.f;
    now = canvases.update(s, kView, textures())[0].revision;
    EXPECT_NE(now, before);
    before = now;

    s.get_component<ui_image_component>(&panel)->tint.a = 0.5f;
    now = canvases.update(s, kView, textures())[0].revision;
    EXPECT_NE(now, before);
    before = now;

    /// the texture it waited for is loaded: it is drawn now
    const std::span<const canvas_draw> loaded = canvases.update(s, kView, textures(true));
    EXPECT_NE(loaded[0].revision, before);
    EXPECT_EQ(loaded[0].vertices.size(), 12u);
    EXPECT_EQ(loaded[0].batches.size(), 2u);
    before = loaded[0].revision;

    s.set_object_visible(panel.id, false);
    const std::span<const canvas_draw> hidden = canvases.update(s, kView, textures(true));
    EXPECT_NE(hidden[0].revision, before);
    EXPECT_EQ(hidden[0].vertices.size(), 6u);
    before = hidden[0].revision;

    scene_object& added = make_element(s, "Added", canvas, box(0.f, 60.f, 10.f, 70.f));
    add_image(s, added, glm::vec4(1.f));
    EXPECT_NE(canvases.update(s, kView, textures(true))[0].revision, before);

    /// and once more with nothing changed
    before = canvases.update(s, kView, textures(true))[0].revision;
    EXPECT_EQ(canvases.update(s, kView, textures(true))[0].revision, before);
    EXPECT_EQ(canvases.counts().made_again, 0u);
  }

  TEST_F(game_ui_tests, only_the_canvas_that_changed_is_made_again_and_canvases_are_drawn_by_their_number) {
    scene s("Game UI Scene");
    scene_object& below = make_canvas(s, "Below");
    add_image(s, make_element(s, "A", below, box(0.f, 0.f, 10.f, 10.f)), glm::vec4(1.f));
    scene_object& above = make_canvas(s, "Above");
    scene_object& moved = make_element(s, "B", above, box(0.f, 0.f, 10.f, 10.f));
    add_image(s, moved, glm::vec4(1.f));
    gui::scene_canvases& canvases = s.canvases();

    std::span<const canvas_draw> drawn = canvases.update(s, kView, textures());
    ASSERT_EQ(drawn.size(), 2u);
    /// the same number: the one made later is over the one made earlier
    EXPECT_EQ(drawn[0].id, below.id);
    EXPECT_EQ(drawn[1].id, above.id);
    const uint64_t below_was = drawn[0].revision;
    const uint64_t above_was = drawn[1].revision;

    s.get_component<ui_rect_component>(&moved)->offset_min.x = 3.f;
    drawn = canvases.update(s, kView, textures());
    EXPECT_EQ(canvases.counts().made_again, 1u);
    EXPECT_EQ(drawn[0].revision, below_was);
    EXPECT_NE(drawn[1].revision, above_was);

    /// a higher number is drawn later, whenever it was made
    s.get_component<ui_canvas_component>(&below)->order = 5;
    drawn = canvases.update(s, kView, textures());
    EXPECT_EQ(drawn[0].id, above.id);
    EXPECT_EQ(drawn[1].id, below.id);
    /// and its number alone changes nothing that is drawn in it
    EXPECT_EQ(canvases.counts().made_again, 0u);

    /// a canvas that is hidden is not drawn, and one that is gone is let go
    s.get_component<ui_canvas_component>(&above)->visible = false;
    EXPECT_EQ(canvases.update(s, kView, textures()).size(), 1u);
    s.destroy_object(below.id);
    EXPECT_TRUE(canvases.update(s, kView, textures()).empty());
    EXPECT_EQ(canvases.counts().canvases, 0u);
  }

  TEST_F(game_ui_tests, a_scene_with_no_canvas_has_nothing_to_draw) {
    scene s("Plain Scene");
    scene_object& object = s.create_object("Thing");
    s.add_component<ui_rect_component>(&object, ui_rect_component{});
    add_image(s, object, glm::vec4(1.f));
    /// a rectangle with no canvas above it is laid out by nothing
    EXPECT_TRUE(s.canvases().update(s, kView, textures()).empty());
    EXPECT_EQ(s.canvases().counts().elements, 0u);
  }

  TEST_F(game_ui_tests, a_text_is_laid_out_in_its_rectangle_as_one_run_of_its_fonts_glyphs) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    /// 100 units wide and 50 high, its bottom left at 10, 20
    scene_object& label = make_element(s, "Label", canvas, box(10.f, 20.f, 110.f, 70.f));
    add_text(s, label, "AB");

    const std::span<const canvas_draw> drawn = s.canvases().update(s, kView, textures(), fonts());
    ASSERT_EQ(drawn.size(), 1u);
    const canvas_draw& made = drawn[0];
    ASSERT_EQ(made.vertices.size(), 12u);
    ASSERT_EQ(made.batches.size(), 1u);
    EXPECT_EQ(made.batches[0].texture.id, 605u);
    EXPECT_FLOAT_EQ(made.batches[0].distance_range, 4.f);
    EXPECT_EQ(made.batches[0].vertex_count, 12u);

    /// an em is 10 units: the line's top is the rectangle's, its baseline 10 under it.
    ///  the A's bottom left, with the bottom left of its place in the font's texture
    EXPECT_EQ(made.vertices[0].position, glm::vec2(10.f, 60.f));
    EXPECT_EQ(made.vertices[0].uv, glm::vec2(0.1f, 0.4f));
    /// its top right, with the top right
    EXPECT_EQ(made.vertices[2].position, glm::vec2(15.f, 70.f));
    EXPECT_EQ(made.vertices[2].uv, glm::vec2(0.3f, 0.2f));
    EXPECT_EQ(made.vertices[0].color, glm::vec4(1.f, 0.f, 0.f, 1.f));
    /// the B half an em on, less the tenth the two are closer by
    EXPECT_EQ(made.vertices[6].position, glm::vec2(14.f, 60.f));
    EXPECT_EQ(made.vertices[6].uv, glm::vec2(0.5f, 0.8f));

    /// the rectangle is what is at a point, and not each glyph
    ASSERT_EQ(s.canvases().elements_of(canvas.id).size(), 1u);
    EXPECT_EQ(s.canvases().elements_of(canvas.id)[0].object, label.id);
  }

  TEST_F(game_ui_tests, a_text_is_drawn_over_the_picture_of_its_own_object_and_another_font_is_another_draw) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& plate = make_element(s, "Plate", canvas, box(0.f, 0.f, 100.f, 50.f));
    add_image(s, plate, { 0.f, 0.f, 0.f, 1.f });
    add_text(s, plate, "AB");
    scene_object& other_text = make_element(s, "Other", canvas, box(0.f, 50.f, 100.f, 100.f));
    add_text(s, other_text, "AAA");
    /// in the engine's own font, which is another texture
    scene_object& unnamed = make_element(s, "Unnamed", canvas, box(100.f, 0.f, 200.f, 50.f));
    add_text(s, unnamed, "B", 0);

    const canvas_draw& made = s.canvases().update(s, kView, textures(), fonts())[0];
    ASSERT_EQ(made.batches.size(), 3u);
    /// the plate, a flat colour and no field
    EXPECT_EQ(made.batches[0].texture.id, 0u);
    EXPECT_FLOAT_EQ(made.batches[0].distance_range, 0.f);
    EXPECT_EQ(made.batches[0].vertex_count, 6u);
    /// the two texts in one font are one run, though they are two objects
    EXPECT_EQ(made.batches[1].texture.id, 605u);
    EXPECT_EQ(made.batches[1].first_vertex, 6u);
    EXPECT_EQ(made.batches[1].vertex_count, 30u);
    EXPECT_EQ(made.batches[2].texture.id, 600u);
    EXPECT_EQ(made.batches[2].vertex_count, 6u);
  }

  TEST_F(game_ui_tests, a_text_whose_font_is_not_ready_is_not_drawn_until_it_is) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& label = make_element(s, "Label", canvas, box(0.f, 0.f, 100.f, 50.f));
    add_text(s, label, "AB");
    gui::scene_canvases& canvases = s.canvases();

    EXPECT_TRUE(canvases.update(s, kView, textures(), fonts(false))[0].vertices.empty());
    /// and it is not laid out again while it waits
    canvases.update(s, kView, textures(), fonts(false));
    EXPECT_EQ(canvases.counts().made_again, 0u);

    EXPECT_EQ(canvases.update(s, kView, textures(), fonts())[0].vertices.size(), 12u);
    EXPECT_EQ(canvases.counts().made_again, 1u);

    /// a text in a font that is no asset at all is never drawn, and nobody asked for
    ///  fonts draws no text
    s.get_component<ui_text_component>(&label)->font_asset_id = 77;
    EXPECT_TRUE(canvases.update(s, kView, textures(), fonts())[0].vertices.empty());
    s.get_component<ui_text_component>(&label)->font_asset_id = 5;
    EXPECT_TRUE(canvases.update(s, kView, textures())[0].vertices.empty());
  }

  TEST_F(game_ui_tests, a_text_nothing_changed_in_is_not_laid_out_again_and_every_change_to_it_is_seen) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& label = make_element(s, "Label", canvas, box(0.f, 0.f, 100.f, 50.f));
    ui_text_component& text = add_text(s, label, "AB");
    gui::scene_canvases& canvases = s.canvases();

    uint64_t before = canvases.update(s, kView, textures(), fonts())[0].revision;
    for (int32_t i = 0; i < 3; ++i) {
      EXPECT_EQ(canvases.update(s, kView, textures(), fonts())[0].revision, before);
      EXPECT_EQ(canvases.counts().made_again, 0u);
    }

    const auto changed = [&](const std::string_view what) {
      const uint64_t now = canvases.update(s, kView, textures(), fonts())[0].revision;
      EXPECT_NE(now, before) << what;
      EXPECT_EQ(canvases.counts().made_again, 1u) << what;
      before = now;
      EXPECT_EQ(canvases.update(s, kView, textures(), fonts())[0].revision, before) << what;
    };
    text.text = "BA";
    changed("the string");
    text.size = 12.f;
    changed("the size");
    text.color = { 0.f, 1.f, 0.f, 1.f };
    changed("the colour");
    text.align = text_align::RIGHT;
    changed("the side it is put at");
    text.vertical = text_vertical_align::BOTTOM;
    changed("the end it is put at");
    text.wrap = false;
    changed("whether it wraps");
    text.font_asset_id = 0;
    changed("the font");
    text.visible = false;
    changed("whether it is shown");
    EXPECT_TRUE(canvases.update(s, kView, textures(), fonts())[0].vertices.empty());
  }

  TEST_F(game_ui_tests, a_font_file_is_a_font_asset_by_its_ending_and_a_baked_font_is_one_too) {
    EXPECT_EQ(asset::get_type_from_extension(".ttf"), asset::FONT);
    EXPECT_EQ(asset::get_type_from_extension(".otf"), asset::FONT);
    EXPECT_EQ(asset::get_type_from_extension(std::string{ kBakedFontExtension }), asset::FONT);
    EXPECT_EQ(get_asset_type_tag_name(asset::FONT), "font");
    EXPECT_EQ(kAssetTypeNames[static_cast<size_t>(asset::FONT)].display_name, "Font");
    EXPECT_EQ(asset::get_filesystem_directory(asset::FONT), "fonts");
    EXPECT_EQ(get_asset_event_name(asset::FONT, "asset-loaded"), "font.asset-loaded");
  }

  TEST_F(game_ui_tests, a_text_goes_through_both_forms_of_a_scene_file) {
    using namespace serialization;
    scene source("Game UI Source");
    scene_object& canvas_object = make_canvas(source, "HUD");
    scene_object& label = make_element(source, "Score", canvas_object, box(0.f, 0.f, 80.f, 20.f));
    source.add_component<ui_text_component>(&label, ui_text_component{
                                                      .text = "Score: 10\nLives \xC3\xA9",
                                                      .size = 18.5f,
                                                      .color = { 0.9f, 0.8f, 0.7f, 0.6f },
                                                      .align = text_align::RIGHT,
                                                      .vertical = text_vertical_align::MIDDLE,
                                                      .wrap = false,
                                                    });

    const scene_document doc = capture_scene(source, default_codec_services());
    const auto check = [](const scene_document& from, const std::string_view form) {
      scene target("Game UI Target");
      instantiate_scene(target, from, default_codec_services());
      scene_object* placed = target.find_object("Score");
      ASSERT_NE(placed, nullptr) << form;
      const ui_text_component* read = target.get_component<ui_text_component>(placed);
      ASSERT_NE(read, nullptr) << form;
      EXPECT_EQ(read->text, "Score: 10\nLives \xC3\xA9") << form;
      EXPECT_EQ(read->font_asset_id, 0u) << form;
      EXPECT_FLOAT_EQ(read->size, 18.5f) << form;
      EXPECT_EQ(read->color, glm::vec4(0.9f, 0.8f, 0.7f, 0.6f)) << form;
      EXPECT_EQ(read->align, text_align::RIGHT) << form;
      EXPECT_EQ(read->vertical, text_vertical_align::MIDDLE) << form;
      EXPECT_FALSE(read->wrap) << form;
      EXPECT_TRUE(read->visible) << form;
    };

    check(doc, "as captured");

    const scene_parse_result from_bytes = parse_scene_binary(write_scene_binary(doc));
    ASSERT_TRUE(from_bytes.document.has_value()) << from_bytes.error;
    check(*from_bytes.document, "binary");

    const std::string text = write_scene_toml(doc);
    EXPECT_NE(text.find("ui-text"), std::string::npos);
    const scene_parse_result from_text = parse_scene_toml(text);
    ASSERT_TRUE(from_text.document.has_value()) << from_text.error;
    check(*from_text.document, "text");
  }

  TEST_F(game_ui_tests, the_topmost_button_under_the_pointer_is_the_one_it_is_over) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& first = make_element(s, "First", canvas, box(10.f, 10.f, 60.f, 40.f));
    add_button(s, first);
    /// drawn after the first and over a part of it
    scene_object& second = make_element(s, "Second", canvas, box(40.f, 10.f, 90.f, 40.f));
    add_button(s, second);
    /// a picture with no button, over both: the pointer goes through it
    scene_object& cover = make_element(s, "Cover", canvas, box(0.f, 0.f, 100.f, 50.f));
    add_image(s, cover, { 1.f, 1.f, 1.f, 0.2f });
    gui::scene_canvases& canvases = s.canvases();

    /// nothing is laid out yet, so nothing is under anything
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).hovered, 0u);
    canvases.update(s, kView, textures(), fonts());

    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).hovered, first.id);
    EXPECT_EQ(canvases.point(pointer_at(50.f, 20.f)).hovered, second.id);
    EXPECT_EQ(canvases.point(pointer_at(80.f, 20.f)).hovered, second.id);
    EXPECT_EQ(canvases.point(pointer_at(95.f, 20.f)).hovered, 0u);
    EXPECT_EQ(canvases.point(pointer_at(20.f, 45.f)).hovered, 0u);
    /// the left and bottom edges are in a rectangle and the right and top are not
    EXPECT_EQ(canvases.point(pointer_at(10.f, 10.f)).hovered, first.id);
    EXPECT_EQ(canvases.point(pointer_at(90.f, 20.f)).hovered, 0u);

    /// a button that cannot be used lets the pointer through to the one under it
    s.get_component<ui_button_component>(&second)->interactable = false;
    canvases.update(s, kView, textures(), fonts());
    EXPECT_EQ(canvases.point(pointer_at(50.f, 20.f)).hovered, first.id);
    EXPECT_EQ(canvases.point(pointer_at(80.f, 20.f)).hovered, 0u);

    /// a canvas of a higher number is over this one, wherever it is in the scene
    scene_object& over = make_canvas(s, "Over");
    s.get_component<ui_canvas_component>(&over)->order = 5;
    scene_object& top = make_element(s, "Top", over, box(0.f, 0.f, 30.f, 30.f));
    add_button(s, top);
    canvases.update(s, kView, textures(), fonts());
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).hovered, top.id);
    EXPECT_EQ(canvases.point(pointer_at(35.f, 20.f)).hovered, first.id);

    /// no pointer over the picture: nothing is under it
    EXPECT_EQ(canvases.point(std::nullopt).hovered, 0u);
  }

  TEST_F(game_ui_tests, a_press_and_its_release_on_one_button_are_a_click_and_nothing_else_is) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& play = make_element(s, "Play", canvas, box(10.f, 10.f, 60.f, 40.f));
    add_button(s, play);
    scene_object& quit = make_element(s, "Quit", canvas, box(70.f, 10.f, 120.f, 40.f));
    add_button(s, quit);
    gui::scene_canvases& canvases = s.canvases();
    canvases.update(s, kView, textures(), fonts());

    /// over it, pressed on it, held, let go on it
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).pressed, 0u);
    gui::pointed now = canvases.point(pointer_at(20.f, 20.f, true));
    EXPECT_EQ(now.pressed, play.id);
    EXPECT_EQ(now.focused, play.id);
    EXPECT_EQ(now.clicked, 0u);
    EXPECT_EQ(canvases.point(pointer_at(25.f, 25.f, true)).clicked, 0u);
    now = canvases.point(pointer_at(25.f, 25.f));
    EXPECT_EQ(now.clicked, play.id);
    EXPECT_EQ(now.pressed, 0u);
    /// a click is said once
    EXPECT_EQ(canvases.point(pointer_at(25.f, 25.f)).clicked, 0u);
    EXPECT_EQ(canvases.pointing().focused, play.id);

    /// pressed on it and let go off it, on nothing and on another button
    canvases.point(pointer_at(20.f, 20.f, true));
    now = canvases.point(pointer_at(65.f, 20.f, true));
    EXPECT_EQ(now.pressed, play.id);
    EXPECT_EQ(now.hovered, 0u);
    EXPECT_EQ(canvases.point(pointer_at(65.f, 20.f)).clicked, 0u);
    canvases.point(pointer_at(20.f, 20.f, true));
    EXPECT_EQ(canvases.point(pointer_at(80.f, 20.f, true)).hovered, quit.id);
    EXPECT_EQ(canvases.point(pointer_at(80.f, 20.f)).clicked, 0u);

    /// pressed off it and let go on it
    now = canvases.point(pointer_at(65.f, 20.f, true));
    EXPECT_EQ(now.pressed, 0u);
    EXPECT_EQ(now.focused, 0u);
    canvases.point(pointer_at(20.f, 20.f, true));
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).clicked, 0u);

    /// the pointer gone from the picture while a press is held: nothing is held after
    canvases.point(pointer_at(20.f, 20.f, true));
    EXPECT_EQ(canvases.point(std::nullopt).pressed, 0u);
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).clicked, 0u);

    /// a press that came with the pointer already down, from outside the picture, is not
    ///  a press that began on the button
    canvases.point(std::nullopt);
    canvases.point(gui::pointer{ .position = { -5.f, -5.f }, .down = true });
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f, true)).pressed, 0u);
    EXPECT_EQ(canvases.point(pointer_at(20.f, 20.f)).clicked, 0u);
  }

  TEST_F(game_ui_tests, a_buttons_picture_has_the_tint_for_what_the_pointer_is_doing_and_is_made_again_only_when_that_changes) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& play = make_element(s, "Play", canvas, box(10.f, 10.f, 60.f, 40.f));
    add_image(s, play, { 1.f, 0.5f, 0.25f, 1.f });
    ui_button_component& button = add_button(s, play);
    button.normal = { 1.f, 1.f, 1.f, 1.f };
    button.hovered = { 0.5f, 0.5f, 0.5f, 1.f };
    button.pressed = { 0.25f, 0.25f, 0.25f, 1.f };
    button.disabled = { 1.f, 1.f, 1.f, 0.5f };
    gui::scene_canvases& canvases = s.canvases();

    const auto colour = [&]() -> glm::vec4 {
      return canvases.update(s, kView, textures(), fonts())[0].vertices[0].color;
    };
    EXPECT_EQ(colour(), glm::vec4(1.f, 0.5f, 0.25f, 1.f));

    canvases.point(pointer_at(20.f, 20.f));
    EXPECT_EQ(colour(), glm::vec4(0.5f, 0.25f, 0.125f, 1.f));
    EXPECT_EQ(canvases.counts().made_again, 1u);
    /// moved, and still over it: nothing is made again
    canvases.point(pointer_at(30.f, 30.f));
    colour();
    EXPECT_EQ(canvases.counts().made_again, 0u);

    canvases.point(pointer_at(30.f, 30.f, true));
    EXPECT_EQ(colour(), glm::vec4(0.25f, 0.125f, 0.0625f, 1.f));
    /// held and moved off it: as it is at rest, until the pointer is back on it
    canvases.point(pointer_at(90.f, 30.f, true));
    EXPECT_EQ(colour(), glm::vec4(1.f, 0.5f, 0.25f, 1.f));
    canvases.point(pointer_at(30.f, 30.f, true));
    EXPECT_EQ(colour(), glm::vec4(0.25f, 0.125f, 0.0625f, 1.f));
    canvases.point(pointer_at(30.f, 30.f));
    EXPECT_EQ(colour(), glm::vec4(0.5f, 0.25f, 0.125f, 1.f));

    /// no pointer, as when the scene is not playing: at rest
    canvases.point(std::nullopt);
    EXPECT_EQ(colour(), glm::vec4(1.f, 0.5f, 0.25f, 1.f));

    button.interactable = false;
    canvases.point(pointer_at(30.f, 30.f));
    EXPECT_EQ(colour(), glm::vec4(1.f, 0.5f, 0.25f, 0.5f));
    /// the pointer is asked against what was last laid out: from the frame after the
    ///  button was turned off, nothing is under it
    EXPECT_EQ(canvases.point(pointer_at(30.f, 30.f)).hovered, 0u);
  }

  TEST_F(game_ui_tests, a_button_goes_through_both_forms_of_a_scene_file_with_the_functions_it_names) {
    using namespace serialization;
    scene source("Game UI Source");
    scene_object& canvas_object = make_canvas(source, "HUD");
    scene_object& play = make_element(source, "Play", canvas_object, box(0.f, 0.f, 80.f, 20.f));
    ui_button_component button = {};
    button.interactable = false;
    button.hovered = { 0.1f, 0.2f, 0.3f, 0.4f };
    button.on_click.push_back({ .written_in = ui_function_language::LUA, .name = "begin_game" });
    button.on_click.push_back({ .written_in = ui_function_language::DOTNET, .name = "Menu.Begin" });
    button.on_click.push_back({ .written_in = ui_function_language::OCMD, .name = "begin" });
    source.add_component<ui_button_component>(&play, std::move(button));

    const scene_document doc = capture_scene(source, default_codec_services());
    const auto check = [](const scene_document& from, const std::string_view form) {
      scene target("Game UI Target");
      instantiate_scene(target, from, default_codec_services());
      scene_object* placed = target.find_object("Play");
      ASSERT_NE(placed, nullptr) << form;
      const ui_button_component* read = target.get_component<ui_button_component>(placed);
      ASSERT_NE(read, nullptr) << form;
      EXPECT_FALSE(read->interactable) << form;
      EXPECT_EQ(read->normal, glm::vec4(1.f)) << form;
      EXPECT_EQ(read->hovered, glm::vec4(0.1f, 0.2f, 0.3f, 0.4f)) << form;
      ASSERT_EQ(read->on_click.size(), 3u) << form;
      EXPECT_EQ(read->on_click[0], (ui_function{ ui_function_language::LUA, "begin_game" })) << form;
      EXPECT_EQ(read->on_click[1], (ui_function{ ui_function_language::DOTNET, "Menu.Begin" })) << form;
      EXPECT_EQ(read->on_click[2], (ui_function{ ui_function_language::OCMD, "begin" })) << form;
    };

    check(doc, "as captured");

    const scene_parse_result from_bytes = parse_scene_binary(write_scene_binary(doc));
    ASSERT_TRUE(from_bytes.document.has_value()) << from_bytes.error;
    check(*from_bytes.document, "binary");

    const std::string text = write_scene_toml(doc);
    EXPECT_NE(text.find("ui-button"), std::string::npos);
    const scene_parse_result from_text = parse_scene_toml(text);
    ASSERT_TRUE(from_text.document.has_value()) << from_text.error;
    check(*from_text.document, "text");
  }

  TEST_F(game_ui_tests, whoever_edits_is_told_the_topmost_element_at_a_point_and_where_an_element_is) {
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& back = make_element(s, "Back", canvas, box(10.f, 10.f, 110.f, 60.f));
    add_image(s, back, glm::vec4(1.f));
    /// a text with no button over a part of it: what the pointer of a game goes through
    ///  is still what a click in the editor picks
    scene_object& label = make_element(s, "Label", back, box(5.f, 5.f, 45.f, 25.f));
    add_text(s, label, "AB");
    gui::scene_canvases& canvases = s.canvases();

    EXPECT_FALSE(canvases.element_at(pointer_at(20.f, 20.f).position).has_value());
    EXPECT_FALSE(canvases.find_element(back.id).has_value());
    canvases.update(s, kView, textures(), fonts());

    opt<gui::found_element> found = canvases.element_at(pointer_at(20.f, 20.f).position);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->element.object, label.id);
    EXPECT_EQ(found->canvas, canvas.id);
    found = canvases.element_at(pointer_at(100.f, 50.f).position);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->element.object, back.id);
    EXPECT_FALSE(canvases.element_at(pointer_at(150.f, 50.f).position).has_value());

    found = canvases.find_element(label.id);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->canvas, canvas.id);
    EXPECT_EQ(found->element.area, (gui::rect{ { 15.f, 15.f }, { 55.f, 35.f } }));
    /// the canvas itself is no element, and neither is an object with no rectangle
    EXPECT_FALSE(canvases.find_element(canvas.id).has_value());
    EXPECT_FALSE(canvases.find_element(9999).has_value());
  }

  TEST_F(game_ui_tests, a_point_of_the_picture_and_a_point_of_a_canvas_are_turned_into_each_other) {
    scene s("Game UI Scene");
    /// the whole of the view, two pixels a unit
    scene_object& whole = make_canvas(s, "Whole");
    /// the top right quarter of the view, one pixel a unit
    scene_object& quarter = make_canvas(s, "Quarter");
    ui_canvas_component* placed = s.get_component<ui_canvas_component>(&quarter);
    placed->size = { 0.5f, 0.5f };
    placed->position = { 0.5f, 0.5f };
    placed->reference_height = 0.f;
    gui::scene_canvases& canvases = s.canvases();

    EXPECT_FALSE(canvases.to_canvas(whole.id, { 0.f, 0.f }).has_value());
    canvases.update(s, kView, textures(), fonts());

    /// the picture counts from its top left, a canvas from its bottom left
    EXPECT_EQ(canvases.to_canvas(whole.id, { 0.f, 200.f }), opt<glm::vec2>(glm::vec2(0.f, 0.f)));
    EXPECT_EQ(canvases.to_canvas(whole.id, { 400.f, 0.f }), opt<glm::vec2>(glm::vec2(200.f, 100.f)));
    EXPECT_EQ(canvases.to_picture(whole.id, { 50.f, 25.f }), opt<glm::vec2>(glm::vec2(100.f, 150.f)));

    /// the quarter's bottom left is the middle of the picture
    EXPECT_EQ(canvases.to_canvas(quarter.id, { 200.f, 100.f }), opt<glm::vec2>(glm::vec2(0.f, 0.f)));
    EXPECT_EQ(canvases.to_canvas(quarter.id, { 400.f, 0.f }), opt<glm::vec2>(glm::vec2(200.f, 100.f)));
    EXPECT_EQ(canvases.to_picture(quarter.id, { 10.f, 20.f }), opt<glm::vec2>(glm::vec2(210.f, 80.f)));

    /// there and back is where it was
    const glm::vec2 point{ 123.f, 45.f };
    EXPECT_EQ(canvases.to_picture(whole.id, *canvases.to_canvas(whole.id, point)), opt<glm::vec2>(point));
    EXPECT_EQ(canvases.to_picture(quarter.id, *canvases.to_canvas(quarter.id, point)), opt<glm::vec2>(point));

    /// an object that is no canvas has no such points
    EXPECT_FALSE(canvases.to_canvas(9999, point).has_value());
    EXPECT_FALSE(canvases.to_picture(9999, point).has_value());
  }

  TEST_F(game_ui_tests, an_object_is_moved_among_its_siblings_and_that_is_the_order_it_is_drawn_and_saved_in) {
    using namespace serialization;
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& red = make_element(s, "Red", canvas, box(0.f, 0.f, 10.f, 10.f));
    add_image(s, red, { 1.f, 0.f, 0.f, 1.f });
    scene_object& green = make_element(s, "Green", canvas, box(0.f, 0.f, 10.f, 10.f));
    add_image(s, green, { 0.f, 1.f, 0.f, 1.f });
    scene_object& blue = make_element(s, "Blue", canvas, box(0.f, 0.f, 10.f, 10.f));
    add_image(s, blue, { 0.f, 0.f, 1.f, 1.f });

    const auto order = [&](scene& of, natural_t parent) -> ostd::vector<uint64_t> {
      return of.get_children_ids(parent);
    };
    EXPECT_EQ(order(s, canvas.id), (ostd::vector<uint64_t>{ red.id, green.id, blue.id }));

    /// one earlier, and it stops at the front
    EXPECT_TRUE(s.move_among_siblings(blue.id, -1));
    EXPECT_EQ(order(s, canvas.id), (ostd::vector<uint64_t>{ red.id, blue.id, green.id }));
    EXPECT_TRUE(s.move_among_siblings(blue.id, -5));
    EXPECT_EQ(order(s, canvas.id), (ostd::vector<uint64_t>{ blue.id, red.id, green.id }));
    EXPECT_FALSE(s.move_among_siblings(blue.id, -1));
    /// one later, and it stops at the back; by nothing it does not move
    EXPECT_TRUE(s.move_among_siblings(blue.id, 1));
    EXPECT_FALSE(s.move_among_siblings(green.id, 1));
    EXPECT_FALSE(s.move_among_siblings(green.id, 0));
    EXPECT_EQ(order(s, canvas.id), (ostd::vector<uint64_t>{ red.id, blue.id, green.id }));

    /// the last child is drawn last, over the others
    const canvas_draw& made = s.canvases().update(s, kView, textures(), fonts())[0];
    ASSERT_EQ(made.vertices.size(), 18u);
    EXPECT_EQ(made.vertices[0].color, glm::vec4(1.f, 0.f, 0.f, 1.f));
    EXPECT_EQ(made.vertices[6].color, glm::vec4(0.f, 0.f, 1.f, 1.f));
    EXPECT_EQ(made.vertices[12].color, glm::vec4(0.f, 1.f, 0.f, 1.f));

    /// and a scene read back from its file has them in that order
    const scene_parse_result read = parse_scene_toml(write_scene_toml(capture_scene(s, default_codec_services())));
    ASSERT_TRUE(read.document.has_value()) << read.error;
    scene target("Game UI Target");
    instantiate_scene(target, *read.document, default_codec_services());
    scene_object* read_canvas = target.find_object("Canvas");
    ASSERT_NE(read_canvas, nullptr);
    ostd::vector<std::string> names;
    for (const scene_object* child : target.get_children(read_canvas->id)) {
      names.push_back(child->name);
    }
    EXPECT_EQ(names, (ostd::vector<std::string>{ "Red", "Blue", "Green" }));
  }

  TEST_F(game_ui_tests, a_step_moves_the_focus_to_the_nearest_button_that_way) {
    using gui::nav_direction;
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    /// two rows of two, and one far to the right of the top row and a little below it
    scene_object& top_left = make_button(s, "TopLeft", canvas, 10.f, 60.f);
    scene_object& top_right = make_button(s, "TopRight", canvas, 50.f, 60.f);
    scene_object& bottom_left = make_button(s, "BottomLeft", canvas, 10.f, 30.f);
    scene_object& bottom_right = make_button(s, "BottomRight", canvas, 50.f, 30.f);
    scene_object& far_right = make_button(s, "FarRight", canvas, 120.f, 55.f);
    gui::scene_canvases& canvases = s.canvases();
    canvases.update(s, kView, textures(), fonts());

    /// with none in focus the first step gives it to the first button, and goes nowhere
    EXPECT_EQ(canvases.pointing().focused, 0u);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::RIGHT)).focused, top_left.id);
    EXPECT_TRUE(canvases.pointing().focus_shown);

    EXPECT_EQ(canvases.navigate(s, step(nav_direction::RIGHT)).focused, top_right.id);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::DOWN)).focused, bottom_right.id);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::LEFT)).focused, bottom_left.id);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::UP)).focused, top_left.id);
    /// nothing that way: it stays
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::LEFT)).focused, top_left.id);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::UP)).focused, top_left.id);
    /// no step moves nothing
    EXPECT_EQ(canvases.navigate(s, {}).focused, top_left.id);

    /// the one straight ahead before a nearer one askew: right of the bottom right is
    ///  the far one, a little above it, and not the top right, which is no way right
    canvases.focus(bottom_right.id);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::RIGHT)).focused, far_right.id);
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::LEFT)).focused, top_right.id);
  }

  TEST_F(game_ui_tests, the_first_focus_is_the_first_button_of_the_first_canvas_in_the_scenes_tree) {
    using gui::nav_direction;
    scene s("Game UI Scene");
    /// first in the tree, and drawn over the second by its number
    scene_object& first = make_canvas(s, "First");
    s.get_component<ui_canvas_component>(&first)->order = 9;
    scene_object& label = make_element(s, "Label", first, box(0.f, 0.f, 50.f, 10.f));
    add_text(s, label, "AB");
    scene_object& play = make_button(s, "Play", first, 10.f, 60.f);
    make_button(s, "Quit", first, 10.f, 30.f);
    scene_object& second = make_canvas(s, "Second");
    scene_object& other_button = make_button(s, "Other", second, 100.f, 60.f);
    gui::scene_canvases& canvases = s.canvases();
    canvases.update(s, kView, textures(), fonts());

    /// what has no button is passed over, and so is the canvas drawn first
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::DOWN)).focused, play.id);

    /// with the first canvas hidden the first is the second's
    canvases.reset_pointer();
    s.get_component<ui_canvas_component>(&first)->visible = false;
    canvases.update(s, kView, textures(), fonts());
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::DOWN)).focused, other_button.id);

    /// and with no button anywhere there is none to give it to
    canvases.reset_pointer();
    s.get_component<ui_button_component>(&other_button)->interactable = false;
    canvases.update(s, kView, textures(), fonts());
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::DOWN)).focused, 0u);
  }

  TEST_F(game_ui_tests, submit_presses_the_button_in_focus_and_letting_it_go_is_a_click) {
    using gui::nav_direction;
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& play = make_button(s, "Play", canvas, 10.f, 60.f);
    scene_object& quit = make_button(s, "Quit", canvas, 10.f, 30.f);
    gui::scene_canvases& canvases = s.canvases();
    canvases.update(s, kView, textures(), fonts());

    /// with none in focus a submit gives the focus and presses nothing
    gui::pointed now = canvases.navigate(s, { .submit = true });
    EXPECT_EQ(now.focused, play.id);
    EXPECT_EQ(now.pressed, 0u);
    EXPECT_EQ(canvases.navigate(s, {}).clicked, 0u);

    /// held, then let go
    now = canvases.navigate(s, { .submit = true });
    EXPECT_EQ(now.pressed, play.id);
    EXPECT_TRUE(now.held_by_key);
    EXPECT_EQ(now.clicked, 0u);
    EXPECT_EQ(canvases.navigate(s, { .submit = true }).pressed, play.id);
    /// the pointer, off every button with its own button up, does not let the key's press go
    EXPECT_EQ(canvases.point(pointer_at(150.f, 80.f)).pressed, play.id);
    now = canvases.navigate(s, {});
    EXPECT_EQ(now.clicked, play.id);
    EXPECT_EQ(now.pressed, 0u);
    EXPECT_FALSE(now.held_by_key);
    /// a click is said once: the pointer's turn the next frame takes it away
    EXPECT_EQ(canvases.point(std::nullopt).clicked, 0u);

    /// the focus moved while submit is held: the press is let go of and is no click
    canvases.navigate(s, { .submit = true });
    now = canvases.navigate(s, { .move = nav_direction::DOWN, .submit = true });
    EXPECT_EQ(now.focused, quit.id);
    EXPECT_EQ(now.pressed, 0u);
    EXPECT_EQ(canvases.navigate(s, {}).clicked, 0u);

    /// cancel is told in the frame it was pressed
    EXPECT_TRUE(canvases.navigate(s, { .cancel = true }).cancelled);
    canvases.point(std::nullopt);
    EXPECT_FALSE(canvases.navigate(s, {}).cancelled);
  }

  TEST_F(game_ui_tests, the_pointer_coming_over_a_button_takes_the_focus_and_resting_on_it_does_not_take_it_back) {
    using gui::nav_direction;
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& play = make_button(s, "Play", canvas, 10.f, 60.f);
    scene_object& quit = make_button(s, "Quit", canvas, 10.f, 30.f);
    gui::scene_canvases& canvases = s.canvases();
    canvases.update(s, kView, textures(), fonts());

    canvases.point(pointer_at(150.f, 80.f));
    gui::pointed now = canvases.point(pointer_at(15.f, 35.f));
    EXPECT_EQ(now.focused, quit.id);
    EXPECT_FALSE(now.focus_shown);

    /// the keys take it elsewhere, and the pointer, still where it was, leaves it there
    EXPECT_EQ(canvases.navigate(s, step(nav_direction::UP)).focused, play.id);
    now = canvases.point(pointer_at(16.f, 36.f));
    EXPECT_EQ(now.focused, play.id);
    EXPECT_EQ(now.hovered, quit.id);
    EXPECT_TRUE(now.focus_shown);

    /// off it and back on it is coming over it again
    canvases.point(pointer_at(150.f, 80.f));
    EXPECT_EQ(canvases.point(pointer_at(15.f, 35.f)).focused, quit.id);
    /// a press on no button takes the focus from every button
    canvases.point(pointer_at(150.f, 80.f));
    EXPECT_EQ(canvases.point(pointer_at(150.f, 80.f, true)).focused, 0u);
  }

  TEST_F(game_ui_tests, the_button_in_focus_has_its_focused_tint_while_the_keys_were_used_last) {
    using gui::nav_direction;
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& play = make_button(s, "Play", canvas, 10.f, 60.f);
    ui_button_component* button = s.get_component<ui_button_component>(&play);
    button->hovered = { 0.5f, 0.5f, 0.5f, 1.f };
    button->pressed = { 0.25f, 0.25f, 0.25f, 1.f };
    button->focused = { 0.f, 0.f, 1.f, 1.f };
    gui::scene_canvases& canvases = s.canvases();
    const auto colour = [&]() -> glm::vec4 {
      return canvases.update(s, kView, textures(), fonts())[0].vertices[0].color;
    };
    EXPECT_EQ(colour(), glm::vec4(1.f));

    canvases.navigate(s, step(nav_direction::DOWN));
    EXPECT_EQ(colour(), glm::vec4(0.f, 0.f, 1.f, 1.f));
    /// held by the submit key it is pressed, with no pointer on it
    canvases.navigate(s, { .submit = true });
    EXPECT_EQ(colour(), glm::vec4(0.25f, 0.25f, 0.25f, 1.f));
    canvases.navigate(s, {});
    EXPECT_EQ(colour(), glm::vec4(0.f, 0.f, 1.f, 1.f));

    /// the pointer comes over it: it has the focus still, and is drawn as under the
    ///  pointer; when the pointer leaves it is drawn at rest, the pointer having been
    ///  used last
    canvases.point(pointer_at(15.f, 65.f));
    EXPECT_EQ(colour(), glm::vec4(0.5f, 0.5f, 0.5f, 1.f));
    canvases.point(pointer_at(150.f, 80.f));
    EXPECT_EQ(canvases.pointing().focused, play.id);
    EXPECT_EQ(colour(), glm::vec4(1.f));
  }

  TEST_F(game_ui_tests, a_button_that_goes_away_loses_the_focus_and_a_script_gives_it_only_to_a_button) {
    using gui::nav_direction;
    scene s("Game UI Scene");
    scene_object& canvas = make_canvas(s);
    scene_object& play = make_button(s, "Play", canvas, 10.f, 60.f);
    scene_object& quit = make_button(s, "Quit", canvas, 10.f, 30.f);
    scene_object& plain = make_element(s, "Plain", canvas, box(100.f, 0.f, 120.f, 10.f));
    gui::scene_canvases& canvases = s.canvases();
    canvases.update(s, kView, textures(), fonts());

    canvases.focus(quit.id);
    EXPECT_EQ(canvases.pointing().focused, quit.id);
    EXPECT_TRUE(canvases.pointing().focus_shown);
    /// what is no button is not given it, and the one that has it keeps it
    canvases.focus(plain.id);
    canvases.focus(9999);
    EXPECT_EQ(canvases.pointing().focused, quit.id);

    /// turned off while the submit key holds it: neither the focus nor the press is left
    canvases.navigate(s, { .submit = true });
    EXPECT_EQ(canvases.pointing().pressed, quit.id);
    s.get_component<ui_button_component>(&quit)->interactable = false;
    canvases.update(s, kView, textures(), fonts());
    gui::pointed now = canvases.navigate(s, { .submit = true });
    EXPECT_EQ(now.focused, 0u);
    EXPECT_EQ(now.pressed, 0u);
    EXPECT_EQ(canvases.navigate(s, {}).clicked, 0u);

    canvases.focus(play.id);
    canvases.focus(0);
    EXPECT_EQ(canvases.pointing().focused, 0u);

    /// a scene that is not playing has nothing under the pointer, held or in focus
    canvases.focus(play.id);
    canvases.point(pointer_at(15.f, 65.f, true));
    canvases.reset_pointer();
    EXPECT_EQ(canvases.pointing().focused, 0u);
    EXPECT_EQ(canvases.pointing().hovered, 0u);
    EXPECT_EQ(canvases.pointing().pressed, 0u);
  }

  TEST_F(game_ui_tests, a_direction_that_is_held_is_a_step_at_once_one_after_a_wait_and_then_one_after_another) {
    using gui::nav_direction;
    gui::navigation_repeat repeat;
    EXPECT_EQ(repeat.step(nav_direction::NONE, 0.016), nav_direction::NONE);
    EXPECT_EQ(repeat.step(nav_direction::DOWN, 0.016), nav_direction::DOWN);

    /// nothing for the wait, then one
    double waited = 0.0;
    int32_t steps = 0;
    while (waited < gui::navigation_repeat::kWait - 0.02) {
      steps += repeat.step(nav_direction::DOWN, 0.01) != nav_direction::NONE ? 1 : 0;
      waited += 0.01;
    }
    EXPECT_EQ(steps, 0);
    EXPECT_EQ(repeat.step(nav_direction::DOWN, 0.05), nav_direction::DOWN);
    /// and one each time the time between them has gone by, however long a frame is
    EXPECT_EQ(repeat.step(nav_direction::DOWN, 0.05), nav_direction::NONE);
    EXPECT_EQ(repeat.step(nav_direction::DOWN, 0.1), nav_direction::DOWN);
    EXPECT_EQ(repeat.step(nav_direction::DOWN, 5.0), nav_direction::DOWN);
    EXPECT_EQ(repeat.step(nav_direction::DOWN, 0.01), nav_direction::NONE);

    /// another direction is a step at once, and letting go ends it
    EXPECT_EQ(repeat.step(nav_direction::LEFT, 0.01), nav_direction::LEFT);
    EXPECT_EQ(repeat.step(nav_direction::NONE, 0.01), nav_direction::NONE);
    EXPECT_EQ(repeat.step(nav_direction::LEFT, 0.01), nav_direction::LEFT);
  }

  TEST_F(game_ui_tests, what_happened_to_a_button_between_two_frames_is_told_in_order) {
    using gui::button_event;
    ostd::vector<gui::button_change> told;
    const auto between = [&told](const gui::pointed& before, const gui::pointed& after) -> const ostd::vector<gui::button_change>& {
      told.clear();
      gui::changes_between(before, after, told);
      return told;
    };

    EXPECT_TRUE(between({}, {}).empty());
    EXPECT_TRUE(between({ .hovered = 3, .pressed = 3, .focused = 3 }, { .hovered = 3, .pressed = 3, .focused = 3 }).empty());

    /// the pointer goes from one button to another, and the focus with it
    EXPECT_EQ(between({ .hovered = 3, .focused = 3 }, { .hovered = 4, .focused = 4 }),
              (ostd::vector<gui::button_change>{ { button_event::UNHOVERED, 3 }, { button_event::HOVERED, 4 }, { button_event::UNFOCUSED, 3 }, { button_event::FOCUSED, 4 } }));
    EXPECT_EQ(between({}, { .hovered = 4 }), (ostd::vector<gui::button_change>{ { button_event::HOVERED, 4 } }));
    EXPECT_EQ(between({ .hovered = 4 }, {}), (ostd::vector<gui::button_change>{ { button_event::UNHOVERED, 4 } }));

    /// a press, and its release that is a click: the release before the click
    EXPECT_EQ(between({ .hovered = 4 }, { .hovered = 4, .pressed = 4 }), (ostd::vector<gui::button_change>{ { button_event::PRESSED, 4 } }));
    EXPECT_EQ(between({ .hovered = 4, .pressed = 4 }, { .hovered = 4, .clicked = 4 }),
              (ostd::vector<gui::button_change>{ { button_event::RELEASED, 4 }, { button_event::CLICKED, 4 } }));
    /// and one that is not
    EXPECT_EQ(between({ .pressed = 4 }, {}), (ostd::vector<gui::button_change>{ { button_event::RELEASED, 4 } }));

    /// cancel, with the button in focus or with none
    EXPECT_EQ(between({ .focused = 7 }, { .focused = 7, .cancelled = true }), (ostd::vector<gui::button_change>{ { button_event::CANCELLED, 7 } }));
    EXPECT_EQ(between({}, { .cancelled = true }), (ostd::vector<gui::button_change>{ { button_event::CANCELLED, 0 } }));
  }

  TEST_F(game_ui_tests, a_picture_a_text_and_a_button_with_no_rectangle_of_their_own_use_the_one_above_them) {
    scene s("Borrowed");
    scene_object& canvas = make_canvas(s);
    /// a place with nothing on it, and under it three objects with no rectangle: a
    ///  picture, a button under the picture, and the button's words
    scene_object& place = make_element(s, "Place", canvas, box(10.f, 20.f, 50.f, 40.f));
    scene_object& picture = s.create_object("Picture", &place);
    add_image(s, picture, { 0.f, 1.f, 0.f, 1.f });
    scene_object& press = s.create_object("Press", &picture);
    add_button(s, press);
    scene_object& words = s.create_object("Words", &press);
    add_text(s, words, "A");

    gui::scene_canvases canvases;
    const std::span<const canvas_draw> draws = canvases.update(s, kView, textures(), fonts());
    ASSERT_EQ(draws.size(), 1u);
    /// the picture is over the whole of the place, and the letter is in it
    ASSERT_EQ(draws[0].vertices.size(), 12u);
    EXPECT_EQ(draws[0].vertices[0].position, glm::vec2(10.f, 20.f));
    EXPECT_EQ(draws[0].vertices[2].position, glm::vec2(50.f, 40.f));
    EXPECT_GE(draws[0].vertices[6].position.x, 10.f);
    EXPECT_LE(draws[0].vertices[8].position.x, 50.f);
    EXPECT_EQ(canvases.counts().elements, 4u);

    /// each is an element where the place is, and the button is pressed there
    const gui::rect where{ { 10.f, 20.f }, { 50.f, 40.f } };
    for (const scene_object* object : { &place, &picture, &press, &words }) {
      const opt<gui::found_element> found = canvases.find_element(object->id);
      ASSERT_TRUE(found.has_value()) << object->name;
      EXPECT_EQ(found->element.area, where) << object->name;
      EXPECT_EQ(found->element.button, object == &press) << object->name;
    }
    EXPECT_EQ(canvases.point(pointer_at(30.f, 30.f)).hovered, press.id);
    EXPECT_EQ(canvases.point(pointer_at(60.f, 30.f)).hovered, 0u);
    canvases.point(pointer_at(30.f, 30.f, true));
    EXPECT_EQ(canvases.point(pointer_at(30.f, 30.f)).clicked, press.id);

    /// the place moved, all of it goes with it
    s.get_component<ui_rect_component>(&place)->offset_min = { 20.f, 20.f };
    canvases.update(s, kView, textures(), fonts());
    EXPECT_EQ(canvases.counts().made_again, 1u);
    EXPECT_EQ(canvases.find_element(press.id)->element.area.min, glm::vec2(20.f, 20.f));

    /// an object with none of the three and no rectangle is no element
    scene_object& group = s.create_object("Group", &place);
    canvases.update(s, kView, textures(), fonts());
    EXPECT_FALSE(canvases.find_element(group.id).has_value());

    /// with no rectangle on it or above it, nothing of an object is drawn or pressed:
    ///  it is not put over the whole of its canvas, and neither is what is under it
    const size_t drawn_before = canvases.update(s, kView, textures(), fonts())[0].vertices.size();
    scene_object& loose = s.create_object("Loose", &canvas);
    add_image(s, loose, glm::vec4(1.f));
    add_button(s, loose);
    scene_object& under_loose = s.create_object("Under Loose", &loose);
    add_text(s, under_loose, "B");
    const std::span<const canvas_draw> with_loose = canvases.update(s, kView, textures(), fonts());
    EXPECT_EQ(with_loose[0].vertices.size(), drawn_before);
    EXPECT_FALSE(canvases.find_element(loose.id).has_value());
    EXPECT_FALSE(canvases.find_element(under_loose.id).has_value());
    EXPECT_EQ(canvases.point(pointer_at(150.f, 80.f)).hovered, 0u);
    EXPECT_EQ(canvases.counts().elements, 4u);

    /// given a rectangle, it and what is under it are drawn in it
    s.add_component<ui_rect_component>(&loose, box(100.f, 60.f, 180.f, 90.f));
    canvases.update(s, kView, textures(), fonts());
    ASSERT_TRUE(canvases.find_element(under_loose.id).has_value());
    EXPECT_EQ(canvases.find_element(under_loose.id)->element.area, (gui::rect{ { 100.f, 60.f }, { 180.f, 90.f } }));
    EXPECT_EQ(canvases.point(pointer_at(150.f, 80.f)).hovered, loose.id);
  }

  TEST_F(game_ui_tests, a_button_with_no_picture_of_its_own_is_seen_on_the_picture_of_the_rectangle_it_uses) {
    scene s("Seen On");
    scene_object& canvas = make_canvas(s);
    scene_object& plate = make_element(s, "Plate", canvas, box(10.f, 20.f, 50.f, 40.f));
    add_image(s, plate, { 1.f, 0.5f, 0.25f, 1.f });
    scene_object& press = s.create_object("Press", &plate);
    ui_button_component& button = add_button(s, press);
    button.hovered = { 0.5f, 0.5f, 0.5f, 1.f };

    gui::scene_canvases canvases;
    std::span<const canvas_draw> draws = canvases.update(s, kView, textures());
    ASSERT_EQ(draws[0].vertices.size(), 6u);
    EXPECT_EQ(draws[0].vertices[0].color, glm::vec4(1.f, 0.5f, 0.25f, 1.f));

    /// under the pointer, the plate has the button's hovered tint, as if the button
    ///  were on the plate
    canvases.point(pointer_at(30.f, 30.f));
    draws = canvases.update(s, kView, textures());
    EXPECT_EQ(canvases.counts().made_again, 1u);
    ASSERT_EQ(draws[0].vertices.size(), 6u);
    EXPECT_EQ(draws[0].vertices[0].color, glm::vec4(0.5f, 0.25f, 0.125f, 1.f));

    /// with a picture of its own, that is what is tinted, and the plate is as it was
    add_image(s, press, glm::vec4(1.f));
    draws = canvases.update(s, kView, textures());
    ASSERT_EQ(draws[0].vertices.size(), 12u);
    EXPECT_EQ(draws[0].vertices[0].color, glm::vec4(1.f, 0.5f, 0.25f, 1.f));
    EXPECT_EQ(draws[0].vertices[6].color, glm::vec4(0.5f, 0.5f, 0.5f, 1.f));
    EXPECT_EQ(draws[0].vertices[6].position, glm::vec2(10.f, 20.f));
  }

  TEST_F(game_ui_tests, a_canvas_in_the_world_is_sized_in_the_worlds_units_about_where_its_object_is) {
    ui_canvas_component canvas = {};
    canvas.space = canvas_space::WORLD;
    canvas.size = { 4.f, 2.f };
    canvas.reference_height = 100.f;
    EXPECT_FLOAT_EQ(gui::unit_in_world(canvas), 0.02f);
    /// the view is not asked about
    EXPECT_EQ(gui::canvas_rect(canvas, { 400.f, 200.f }).max, glm::vec2(200.f, 100.f));
    EXPECT_EQ(gui::canvas_rect(canvas, { 1.f, 9000.f }).max, glm::vec2(200.f, 100.f));

    const glm::mat4 object = glm::translate(glm::mat4{ 1.f }, glm::vec3{ 10.f, 0.f, 0.f });
    glm::mat4 to_world = gui::world_canvas_to_world(canvas, object);
    expect_near(placed_by(to_world, 100.f, 50.f), { 10.f, 0.f, 0.f }, "its middle");
    expect_near(placed_by(to_world, 0.f, 0.f), { 8.f, -1.f, 0.f }, "its bottom left");
    expect_near(placed_by(to_world, 200.f, 100.f), { 12.f, 1.f, 0.f }, "its top right");

    /// its own move, turn and size are on top of its object's: a quarter turn round up
    ///  puts its right edge two along z, and twice the size makes that four
    canvas.local_position = { 0.f, 3.f, 0.f };
    canvas.local_rotation = { 0.f, 90.f, 0.f };
    canvas.local_scale = { 2.f, 2.f, 2.f };
    to_world = gui::world_canvas_to_world(canvas, object);
    expect_near(placed_by(to_world, 100.f, 50.f), { 10.f, 3.f, 0.f }, "its middle, moved");
    const glm::vec3 right_edge = placed_by(to_world, 200.f, 50.f);
    EXPECT_NEAR(right_edge.x, 10.f, 1e-3f);
    EXPECT_NEAR(right_edge.y, 3.f, 1e-3f);
    EXPECT_NEAR(std::abs(right_edge.z), 4.f, 1e-3f);

    /// with no height to count its units by, a unit is a unit of the world
    canvas.reference_height = 0.f;
    EXPECT_FLOAT_EQ(gui::unit_in_world(canvas), 1.f);
    EXPECT_EQ(gui::canvas_rect(canvas, { 400.f, 200.f }).max, glm::vec2(4.f, 2.f));
  }

  TEST_F(game_ui_tests, a_canvas_of_the_screen_is_shown_in_the_world_where_the_eye_sees_it_as_the_picture_has_it) {
    ui_canvas_component canvas = {};
    canvas.reference_height = 100.f;
    canvas.size = { 0.5f, 0.5f };
    canvas.position = { 0.5f, 0.25f };
    const gui::eye from = eye_at_ten();

    const glm::mat4 to_world = gui::screen_canvas_to_world(canvas, kView, from);
    const gui::rect whole = gui::canvas_rect(canvas, kView);
    /// its corners are in the eye's picture where the game's picture has them
    const glm::vec2 low = picture_of(from, placed_by(to_world, 0.f, 0.f));
    const glm::vec2 high = picture_of(from, placed_by(to_world, whole.max.x, whole.max.y));
    EXPECT_NEAR(low.x, 200.f, 0.01f);
    EXPECT_NEAR(low.y, 150.f, 0.01f);
    EXPECT_NEAR(high.x, 400.f, 0.01f);
    EXPECT_NEAR(high.y, 50.f, 0.01f);
    /// and in front of it, clear of its near plane
    EXPECT_NEAR(placed_by(to_world, 0.f, 0.f).z, 10.f - gui::shown_distance(from), 1e-3f);
    EXPECT_GT(gui::shown_distance(from), from.near_plane);

    /// with no eye it lies at the world's origin, a unit of it a unit of the world
    const glm::mat4 flat = gui::screen_canvas_to_world(canvas, kView, std::nullopt);
    expect_near(placed_by(flat, 0.f, 0.f), { 100.f, 25.f, 0.f }, "its bottom left");
    expect_near(placed_by(flat, 100.f, 50.f), { 200.f, 75.f, 0.f }, "its top right");
  }

  TEST_F(game_ui_tests, a_ray_meets_a_canvas_at_a_point_of_it_and_not_from_behind_where_it_starts) {
    ui_canvas_component canvas = {};
    canvas.space = canvas_space::WORLD;
    canvas.size = { 4.f, 2.f };
    canvas.reference_height = 100.f;
    const glm::mat4 to_world = gui::world_canvas_to_world(canvas, glm::translate(glm::mat4{ 1.f }, glm::vec3{ 10.f, 0.f, 0.f }));

    const opt<gui::canvas_hit> hit = gui::ray_to_canvas(to_world, ray{ { 10.f, 0.5f, 5.f }, { 0.f, 0.f, -1.f } });
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(hit->point.x, 100.f, 1e-2f);
    EXPECT_NEAR(hit->point.y, 75.f, 1e-2f);
    EXPECT_NEAR(hit->distance, 5.f, 1e-4f);

    /// from its other side it is met as well: a point of it is a point of it
    EXPECT_TRUE(gui::ray_to_canvas(to_world, ray{ { 10.f, 0.5f, -5.f }, { 0.f, 0.f, 1.f } }).has_value());
    EXPECT_FALSE(gui::ray_to_canvas(to_world, ray{ { 10.f, 0.5f, 5.f }, { 0.f, 0.f, 1.f } }).has_value()) << "it is behind";
    EXPECT_FALSE(gui::ray_to_canvas(to_world, ray{ { 10.f, 0.5f, 5.f }, { 1.f, 0.f, 0.f } }).has_value()) << "the ray runs along it";

    /// the eye's ray through the middle of its picture is where it looks
    const ray middle = gui::eye_ray(eye_at_ten(), kView, kView * 0.5f);
    expect_near(middle.direction, { 0.f, 0.f, -1.f }, "the middle");
    const ray corner = gui::eye_ray(eye_at_ten(), kView, picture_of(eye_at_ten(), { 3.f, -2.f, 0.f }));
    expect_near(corner.at(glm::length(glm::vec3{ 3.f, -2.f, -10.f })), { 3.f, -2.f, 0.f }, "a point of the world");
  }

  TEST_F(game_ui_tests, a_canvas_in_the_world_is_laid_out_once_and_only_placed_again_when_its_object_moves) {
    scene s("World UI");
    scene_object& sign = make_world_canvas(s, "Sign", { 10.f, 0.f, 0.f }, canvas_layer::IN_WORLD);
    add_image(s, make_element(s, "Plate", sign, box(0.f, 0.f, 200.f, 100.f)), glm::vec4(1.f));

    gui::scene_canvases canvases;
    std::span<const canvas_draw> draws = canvases.update(s, kView, textures());
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(draws[0].place, canvas_place::IN_WORLD);
    ASSERT_EQ(draws[0].vertices.size(), 6u);
    /// the plate is the whole of the canvas, in the canvas's units
    EXPECT_EQ(draws[0].vertices[2].position, glm::vec2(200.f, 100.f));
    expect_near(placed_by(draws[0].to_world, 100.f, 50.f), { 10.f, 0.f, 0.f }, "its middle");
    expect_near(draws[0].at, { 10.f, 0.f, 0.f }, "where it is taken to be");
    const uint64_t revision = draws[0].revision;

    /// in a view of another size nothing of it changes
    draws = canvases.update(s, { 1000.f, 300.f }, textures());
    EXPECT_EQ(canvases.counts().made_again, 0u);

    s.set_transform(&sign, transform{ { -3.f, 2.f, 1.f } });
    draws = canvases.update(s, kView, textures());
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(canvases.counts().made_again, 0u);
    EXPECT_EQ(draws[0].revision, revision);
    expect_near(placed_by(draws[0].to_world, 100.f, 50.f), { -3.f, 2.f, 1.f }, "its middle, moved");

    /// its size is what it is laid out in
    s.get_component<ui_canvas_component>(&sign)->size = { 2.f, 2.f };
    draws = canvases.update(s, kView, textures());
    EXPECT_EQ(canvases.counts().made_again, 1u);
    EXPECT_NE(draws[0].revision, revision);
  }

  TEST_F(game_ui_tests, the_things_of_the_world_are_given_first_then_its_ui_and_the_screen_last) {
    scene s("Places");
    scene_object& hud = make_canvas(s, "HUD");
    add_image(s, make_element(s, "Bar", hud, box(0.f, 0.f, 10.f, 10.f)), glm::vec4(1.f));
    scene_object& marker = make_world_canvas(s, "Marker", { 0.f, 0.f, 0.f });
    add_image(s, make_element(s, "Dot", marker, box(0.f, 0.f, 10.f, 10.f)), glm::vec4(1.f));
    scene_object& sign = make_world_canvas(s, "Sign", { 5.f, 0.f, 0.f }, canvas_layer::IN_WORLD);
    add_image(s, make_element(s, "Plate", sign, box(0.f, 0.f, 10.f, 10.f)), glm::vec4(1.f));

    gui::scene_canvases canvases;
    const std::span<const canvas_draw> draws = canvases.update(s, kView, textures(), {}, eye_at_ten());
    ASSERT_EQ(draws.size(), 3u);
    EXPECT_EQ(draws[0].id, sign.id);
    EXPECT_EQ(draws[0].place, canvas_place::IN_WORLD);
    EXPECT_EQ(draws[1].id, marker.id);
    EXPECT_EQ(draws[1].place, canvas_place::WORLD_UI);
    EXPECT_EQ(draws[2].id, hud.id);
    EXPECT_EQ(draws[2].place, canvas_place::SCREEN);

    /// the one of the screen is in the world too, for a view that is not the game's:
    ///  in front of the eye, where every canvas of the screen is taken to be
    const float in_front = gui::shown_distance(eye_at_ten());
    expect_near(draws[2].at, { 0.f, 0.f, 10.f - in_front }, "the screen's canvases");
    EXPECT_NEAR(placed_by(draws[2].to_world, 0.f, 0.f).z, 10.f - in_front, 1e-3f);
    ASSERT_TRUE(canvases.to_world(hud.id).has_value());
    EXPECT_EQ(*canvases.to_world(hud.id), draws[2].to_world);
    ASSERT_TRUE(canvases.area_of(marker.id).has_value());
    EXPECT_EQ(canvases.area_of(marker.id)->max, glm::vec2(200.f, 100.f));
    EXPECT_FALSE(canvases.to_world(999999).has_value());
  }

  TEST_F(game_ui_tests, the_pointer_reaches_a_button_in_the_world_along_the_eyes_ray) {
    scene s("World Buttons");
    scene_object& far_canvas = make_world_canvas(s, "Far", { 0.f, 0.f, 0.f });
    scene_object& far_button = make_button(s, "Far Button", far_canvas, 90.f, 45.f);
    const gui::eye from = eye_at_ten();

    gui::scene_canvases canvases;
    canvases.update(s, kView, textures(), {}, from);
    /// the button is about the middle of its canvas, which is at the world's origin
    const glm::vec2 on_it = picture_of(from, { 0.f, 0.f, 0.f });
    EXPECT_EQ(canvases.point(gui::pointer{ .position = on_it }).hovered, far_button.id);
    EXPECT_EQ(canvases.point(gui::pointer{ .position = picture_of(from, { 1.5f, 0.f, 0.f }) }).hovered, 0u);
    ASSERT_TRUE(canvases.to_canvas(far_canvas.id, on_it).has_value());
    EXPECT_NEAR(canvases.to_canvas(far_canvas.id, on_it)->x, 100.f, 0.05f);
    ASSERT_TRUE(canvases.to_picture(far_canvas.id, { 100.f, 50.f }).has_value());
    EXPECT_NEAR(canvases.to_picture(far_canvas.id, { 100.f, 50.f })->x, on_it.x, 0.01f);

    /// a click is a press and a release on it, as on the screen
    canvases.point(gui::pointer{ .position = on_it, .down = true });
    EXPECT_EQ(canvases.point(gui::pointer{ .position = on_it }).clicked, far_button.id);

    /// a nearer canvas with a button there is in front of it
    scene_object& near_canvas = make_world_canvas(s, "Near", { 0.f, 0.f, 4.f });
    scene_object& near_button = make_button(s, "Near Button", near_canvas, 90.f, 45.f);
    canvases.update(s, kView, textures(), {}, from);
    EXPECT_EQ(canvases.point(gui::pointer{ .position = on_it }).hovered, near_button.id);

    /// and a button of the screen is over both
    scene_object& hud = make_canvas(s, "HUD");
    scene_object& hud_button = make_button(s, "HUD Button", hud, 90.f, 45.f);
    canvases.update(s, kView, textures(), {}, from);
    EXPECT_EQ(canvases.point(gui::pointer{ .position = kView * 0.5f }).hovered, hud_button.id);

    /// with nowhere to see the picture from, nothing in the world is reached
    s.destroy_object(hud.id);
    canvases.update(s, kView, textures());
    EXPECT_EQ(canvases.point(gui::pointer{ .position = on_it }).hovered, 0u);
    EXPECT_FALSE(canvases.to_picture(near_canvas.id, { 100.f, 50.f }).has_value());
  }

  TEST_F(game_ui_tests, a_ray_meets_the_nearest_element_of_any_canvas_where_the_world_has_it) {
    scene s("Picked");
    scene_object& hud = make_canvas(s, "HUD");
    scene_object& panel = make_element(s, "Panel", hud, box(0.f, 0.f, 200.f, 100.f));
    scene_object& label = make_element(s, "Label", panel, box(90.f, 40.f, 110.f, 60.f));
    scene_object& sign = make_world_canvas(s, "Sign", { 0.f, 0.f, 0.f }, canvas_layer::IN_WORLD);
    scene_object& plate = make_element(s, "Plate", sign, box(0.f, 0.f, 200.f, 100.f));
    const gui::eye from = eye_at_ten();

    gui::scene_canvases canvases;
    canvases.update(s, kView, textures(), {}, from);

    /// from behind the eye, through the middle of its picture: the screen's canvas is
    ///  nearer than the sign, and on it the element drawn last is on top
    opt<gui::met_element> met = canvases.element_on(ray{ { 0.f, 0.f, 20.f }, { 0.f, 0.f, -1.f } });
    ASSERT_TRUE(met.has_value());
    EXPECT_EQ(met->found.element.object, label.id);
    EXPECT_EQ(met->found.canvas, hud.id);
    EXPECT_NEAR(met->distance, 10.f + gui::shown_distance(from), 1e-3f);

    /// from between the two, only the sign is in front
    met = canvases.element_on(ray{ { 0.f, 0.f, 5.f }, { 0.f, 0.f, -1.f } });
    ASSERT_TRUE(met.has_value());
    EXPECT_EQ(met->found.element.object, plate.id);
    EXPECT_NEAR(met->distance, 5.f, 1e-3f);

    EXPECT_FALSE(canvases.element_on(ray{ { 50.f, 50.f, 5.f }, { 0.f, 0.f, -1.f } }).has_value());
  }

  TEST_F(game_ui_tests, a_canvas_in_the_world_goes_through_both_forms_of_a_scene_file) {
    using namespace serialization;
    scene source("World UI Source");
    scene_object& sign = make_world_canvas(source, "Sign", { 1.f, 2.f, 3.f }, canvas_layer::IN_WORLD);
    ui_canvas_component* made = source.get_component<ui_canvas_component>(&sign);
    made->local_position = { 0.f, 0.5f, 0.f };
    made->local_rotation = { 0.f, 45.f, 0.f };
    made->local_scale = { 2.f, 2.f, 1.f };

    const scene_document doc = capture_scene(source, default_codec_services());
    const auto check = [](const scene_document& from, const std::string_view form) {
      scene target("World UI Target");
      instantiate_scene(target, from, default_codec_services());
      scene_object* read_object = target.find_object("Sign");
      ASSERT_NE(read_object, nullptr) << form;
      const ui_canvas_component* read = target.get_component<ui_canvas_component>(read_object);
      ASSERT_NE(read, nullptr) << form;
      EXPECT_EQ(read->space, canvas_space::WORLD) << form;
      EXPECT_EQ(read->layer, canvas_layer::IN_WORLD) << form;
      EXPECT_EQ(read->size, glm::vec2(4.f, 2.f)) << form;
      EXPECT_EQ(read->local_position, glm::vec3(0.f, 0.5f, 0.f)) << form;
      EXPECT_EQ(read->local_rotation, glm::vec3(0.f, 45.f, 0.f)) << form;
      EXPECT_EQ(read->local_scale, glm::vec3(2.f, 2.f, 1.f)) << form;
    };
    check(doc, "as captured");
    const scene_parse_result from_bytes = parse_scene_binary(write_scene_binary(doc));
    ASSERT_TRUE(from_bytes.document.has_value()) << from_bytes.error;
    check(*from_bytes.document, "binary");
    const scene_parse_result from_text = parse_scene_toml(write_scene_toml(doc));
    ASSERT_TRUE(from_text.document.has_value()) << from_text.error;
    check(*from_text.document, "text");
  }

  TEST_F(game_ui_tests, the_three_components_go_through_both_forms_of_a_scene_file) {
    using namespace serialization;
    scene source("Game UI Source");
    scene_object& canvas_object = source.create_object("HUD");
    ui_canvas_component canvas = {};
    canvas.size = { 0.3f, 1.f };
    canvas.position = { 0.7f, 0.f };
    canvas.reference_height = 720.f;
    canvas.order = 4;
    source.add_component<ui_canvas_component>(&canvas_object, std::move(canvas));
    scene_object& panel = make_element(source, "Panel", canvas_object,
                                       { .anchor_min = { 0.25f, 0.5f }, .anchor_max = { 0.75f, 1.f }, .offset_min = { 4.f, -8.f }, .offset_max = { -4.f, 8.f } });
    add_image(source, panel, { 0.1f, 0.2f, 0.3f, 0.4f });

    const scene_document doc = capture_scene(source, default_codec_services());
    const auto check = [](const scene_document& from, const std::string_view form) {
      scene target("Game UI Target");
      instantiate_scene(target, from, default_codec_services());
      scene_object* hud = target.find_object("HUD");
      scene_object* placed = target.find_object("Panel");
      ASSERT_NE(hud, nullptr) << form;
      ASSERT_NE(placed, nullptr) << form;

      const ui_canvas_component* read = target.get_component<ui_canvas_component>(hud);
      ASSERT_NE(read, nullptr) << form;
      EXPECT_EQ(read->space, canvas_space::SCREEN) << form;
      EXPECT_EQ(read->size, glm::vec2(0.3f, 1.f)) << form;
      EXPECT_EQ(read->position, glm::vec2(0.7f, 0.f)) << form;
      EXPECT_FLOAT_EQ(read->reference_height, 720.f) << form;
      EXPECT_EQ(read->order, 4) << form;
      EXPECT_TRUE(read->visible) << form;

      const ui_rect_component* area = target.get_component<ui_rect_component>(placed);
      ASSERT_NE(area, nullptr) << form;
      EXPECT_EQ(area->anchor_min, glm::vec2(0.25f, 0.5f)) << form;
      EXPECT_EQ(area->anchor_max, glm::vec2(0.75f, 1.f)) << form;
      EXPECT_EQ(area->offset_min, glm::vec2(4.f, -8.f)) << form;
      EXPECT_EQ(area->offset_max, glm::vec2(-4.f, 8.f)) << form;

      const ui_image_component* image = target.get_component<ui_image_component>(placed);
      ASSERT_NE(image, nullptr) << form;
      EXPECT_EQ(image->tint, glm::vec4(0.1f, 0.2f, 0.3f, 0.4f)) << form;
      EXPECT_EQ(image->texture_asset_id, 0u) << form;
    };

    check(doc, "as captured");

    const scene_parse_result from_bytes = parse_scene_binary(write_scene_binary(doc));
    ASSERT_TRUE(from_bytes.document.has_value()) << from_bytes.error;
    check(*from_bytes.document, "binary");

    const std::string text = write_scene_toml(doc);
    EXPECT_NE(text.find("ui-canvas"), std::string::npos);
    EXPECT_NE(text.find("ui-rect"), std::string::npos);
    EXPECT_NE(text.find("ui-image"), std::string::npos);
    const scene_parse_result from_text = parse_scene_toml(text);
    ASSERT_TRUE(from_text.document.has_value()) << from_text.error;
    check(*from_text.document, "text");
  }

}  // namespace other
