/**
 * \file gui/scene_canvases.hpp
 * a scene's canvases as the renderer draws them. once a frame every canvas is walked to
 * see whether anything of it changed; one that did is laid out and made into triangles
 * again, and one that did not keeps what it had, so a frame in which no UI changed lays
 * nothing out and hands the renderer nothing new
 **/
#ifndef OTHER_SCENE_GUI_SCENE_CANVASES_HPP
#define OTHER_SCENE_GUI_SCENE_CANVASES_HPP

#include <functional>
#include <span>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "renderer/canvas_draw.hpp"

#include "gui/gui_layout.hpp"
#include "text/font.hpp"
#include "text/text_layout.hpp"

namespace other {

  class scene;

  namespace gui {

    /// the texture of a texture asset by its id. nothing while it is not loaded: what
    ///  names it is then not drawn, and is made again once it is
    using texture_lookup = std::function<opt<resource_handle>(natural_t texture_asset_id)>;

    /// the font of a font asset by its id, and the engine's own for 0. nothing while it
    ///  is not ready: a text in it is then not drawn, and is made again once it is. what
    ///  is given must hold until the next update
    using font_lookup = std::function<const font*(natural_t font_asset_id)>;

    /// an element as it was last laid out, for whoever asks what is at a point: an object
    ///  with a rectangle, or one with a picture, a text or a button that uses the
    ///  rectangle above it. with no rectangle on it or above it, it is none
    struct placed_element {
      natural_t object = 0;
      /// its own rectangle, or the one it uses
      rect area = {};
      /// it has a button that can be used: what the pointer presses
      bool button = false;
    };

    /// the pointer over the picture the game's UI is drawn in
    struct pointer {
      /// in the picture's pixels from its top left, as a mouse says where it is
      glm::vec2 position{ 0.f };
      /// its button is held
      bool down = false;
    };

    /// an element as it was last laid out, and the canvas it is on
    struct found_element {
      natural_t canvas = 0;
      placed_element element = {};
    };

    /// an element a ray meets, and how far along the ray
    struct met_element {
      found_element found = {};
      float distance = 0.f;
    };

    /// what the pointer, the keys and a gamepad are doing to the buttons, each by its
    ///  object and 0 for none
    struct pointed {
      /// the topmost button under the pointer. what has no button lets the pointer through
      natural_t hovered = 0;
      /// the button a press began on, until the press is let go: the pointer's press on
      ///  the button under it, or the submit key's on the button with the focus
      natural_t pressed = 0;
      /// the button a press began on and was let go on: a click. only in the one frame
      ///  the press was let go in
      natural_t clicked = 0;
      /// the button the keys and a gamepad act on. the pointer coming over a button gives
      ///  it the focus, and so does a press on one; a press on no button takes it away
      natural_t focused = 0;
      /// the press that is held is the submit key's and not the pointer's
      bool held_by_key = false;
      /// the keys or a gamepad were used last, and not the pointer: the button with the
      ///  focus is drawn as having it
      bool focus_shown = false;
      /// cancel was pressed: only in the one frame it was
      bool cancelled = false;
    };

    enum class nav_direction : uint8_t {
      NONE = 0,
      LEFT,
      RIGHT,
      UP,
      DOWN,
    };

    /// what the keys and a gamepad ask of the buttons in one frame
    struct navigation {
      /// one step that way this frame: a press, or a repeat of one that is held
      nav_direction move = nav_direction::NONE;
      /// submit is held
      bool submit = false;
      /// cancel went down this frame
      bool cancel = false;
    };

    /// a direction that is held, as steps: one at once, one more after a wait, and then
    ///  one after another while it is held
    struct navigation_repeat {
      constexpr static double kWait = 0.4;
      constexpr static double kEvery = 0.12;

      nav_direction held = nav_direction::NONE;
      double left = 0.0;

      /// the step to take this frame, if any, for the direction held now
      nav_direction step(nav_direction now, double dt);
    };

    /// something that happened to a button, for whoever is to be told of it
    enum class button_event : uint8_t {
      HOVERED = 0,
      UNHOVERED,
      PRESSED,
      RELEASED,
      CLICKED,
      FOCUSED,
      UNFOCUSED,
      /// cancel was pressed; the button is the one with the focus, or none
      CANCELLED,

      NUM_BUTTON_EVENTS,
    };

    struct button_change {
      button_event what = button_event::HOVERED;
      natural_t button = 0;

      bool operator==(const button_change&) const = default;
    };

    /// what happened between two frames, in the order it is told: what was left before
    ///  what was come to, a release before the click it made
    void changes_between(const pointed& before, const pointed& after, ostd::vector<button_change>& out);

    struct canvas_counts {
      /// canvases walked in the last update, and the elements under them
      size_t canvases = 0;
      size_t elements = 0;
      /// canvases made again in the last update, and since the scene began
      size_t made_again = 0;
      uint64_t made_in_all = 0;
      /// what the last update took, and the part of it that made canvases again
      double update_ms = 0.0;
      double made_ms = 0.0;
      /// what the last asking of where the pointer is took
      double point_ms = 0.0;
    };

    class scene_canvases {
     public:
      /// once a frame, with the size of the picture the game's UI is drawn in and where
      ///  that picture is seen from, if from anywhere. what it gives holds until the next
      ///  update: the canvases in the world first, and then those of the screen in the
      ///  order they are drawn
      std::span<const canvas_draw> update(scene& s, const glm::vec2& view_size, const texture_lookup& textures, const font_lookup& fonts = {}, const opt<eye>& seen_from = {});

      /// once a frame, before update, with the pointer where it is over the picture and
      ///  nothing where it is not over it, or the scene is not playing: no button is then
      ///  under it or held. it is asked against what the last update laid out
      const pointed& point(const opt<pointer>& at);
      const pointed& pointing() const { return pointer_now; }

      /// once a frame after point, while the scene plays: a step moves the focus to the
      ///  nearest button that way, submit presses the button with the focus and its
      ///  release clicks it. with no button in focus the first step, or the first
      ///  submit, gives the focus to the first button of the first canvas in the
      ///  scene's tree, and does no more
      const pointed& navigate(scene& s, const navigation& in);
      /// gives a button the focus, or takes it from every button with 0. a button that
      ///  is not drawn or cannot be used is not given it
      void focus(natural_t button);
      /// the scene is not playing: nothing is under the pointer, held or in focus
      void reset_pointer();

      /// the elements of a canvas as last laid out, in the order they are drawn: a later
      ///  one is over an earlier. empty for an object that is no canvas, or not drawn
      std::span<const placed_element> elements_of(natural_t canvas_object) const;

      /// the topmost element of any kind at a point of the game's picture, which is in
      ///  the picture's pixels from its top left, and an element by its object. nothing
      ///  where there is none, or it is not drawn
      opt<found_element> element_at(const glm::vec2& picture_point) const;
      opt<found_element> find_element(natural_t object) const;
      /// a point of the game's picture as a point of a canvas, in the canvas's units from
      ///  its bottom left, and back. a canvas in the world is asked along the ray from
      ///  where the picture is seen from. nothing for an object that is no canvas, one
      ///  not drawn, or a canvas in the world that the point does not reach
      opt<glm::vec2> to_canvas(natural_t canvas, const glm::vec2& picture_point) const;
      opt<glm::vec2> to_picture(natural_t canvas, const glm::vec2& canvas_point) const;

      /// for whoever edits in a view that is not the game's, where every canvas is in the
      ///  world: the nearest element a ray meets, a canvas's units as a place in the
      ///  world, and a canvas's own rectangle. nothing for a canvas that is not drawn
      opt<met_element> element_on(const ray& r) const;
      opt<glm::mat4> to_world(natural_t canvas) const;
      opt<rect> area_of(natural_t canvas) const;

      const canvas_counts& counts() const { return last_counts; }
      void clear();

     private:
      struct kept_canvas {
        uint64_t hash = 0;
        uint64_t revision = 0;
        bool made = false;
        /// the update it was last walked in: one that is gone is let go
        uint64_t seen = 0;
        ostd::vector<canvas_vertex> vertices = {};
        ostd::vector<canvas_batch> batches = {};
        ostd::vector<placed_element> elements = {};
        /// where it was when it was last walked: what a point of the picture, or of a
        ///  ray, is turned into a point of the canvas by
        ui_canvas_component placed = {};
        canvas_place place = canvas_place::SCREEN;
        glm::mat4 to_world{ 1.f };
        rect whole = {};
      };

      struct drawn_canvas {
        int32_t order = 0;
        canvas_draw draw = {};
      };

      /// a point of the game's picture as a point of a canvas, and how far from where
      ///  the picture is seen from: nothing for a canvas of the screen
      opt<canvas_hit> in_canvas(const kept_canvas& canvas, const glm::vec2& picture_point) const;
      /// the topmost element at a point of the game's picture, of any kind or a button
      opt<found_element> under(const glm::vec2& picture_point, bool buttons_only) const;

      ostd::unordered_map<natural_t, kept_canvas> kept = {};
      ostd::vector<drawn_canvas> drawn = {};
      ostd::vector<canvas_draw> frame = {};
      /// a text's glyphs between being laid out and being written as triangles
      ostd::vector<placed_glyph> glyphs = {};
      /// the canvases as last drawn, the one on top last, and the picture's size and
      ///  where it was seen from then
      ostd::vector<natural_t> order = {};
      glm::vec2 last_view_size{ 0.f };
      opt<eye> last_eye = {};
      pointed pointer_now = {};
      bool pointer_was_down = false;
      bool submit_was_down = false;
      /// what was under the pointer the frame before: coming over a button is what
      ///  gives it the focus, and not resting on it
      natural_t hovered_before = 0;

      /// whether an object is a button that is drawn and can be used
      bool is_button(natural_t object) const;
      natural_t first_button(scene& s) const;
      natural_t button_towards(natural_t from, nav_direction way) const;
      uint64_t updates = 0;
      uint64_t next_revision = 1;
      canvas_counts last_counts = {};
    };

  }  // namespace gui
}  // namespace other

#endif  // OTHER_SCENE_GUI_SCENE_CANVASES_HPP
