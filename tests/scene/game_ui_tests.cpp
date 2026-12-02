/**
 * \file tests/scene/game_ui_tests.cpp
 *
 * game UI with no GPU: where a canvas is in a view and what a unit is inside it, a
 * rectangle from its parent's, what is made of a canvas for the renderer and in what
 * order, that a canvas nothing changed in is not made again, a text laid out into its
 * canvas in its font, and the components through a scene's two file forms
 **/
#include <gtest/gtest.h>

#include "serialization/scene_serializer.hpp"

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
