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

    /// an element as it was last laid out: for whoever asks what is at a point
    struct placed_element {
      natural_t object = 0;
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

    /// what the pointer is doing to the buttons, each by its object and 0 for none
    struct pointed {
      /// the topmost button under the pointer. what has no button lets the pointer through
      natural_t hovered = 0;
      /// the button a press began on, until the press is let go
      natural_t pressed = 0;
      /// the button a press began on and was let go on: a click. only in the one frame
      ///  the press was let go in
      natural_t clicked = 0;
      /// the button last pressed, until a press that is on no button
      natural_t focused = 0;
    };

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
      /// once a frame, with the size of the picture the game's UI is drawn in. what it
      ///  gives is in the order the canvases are drawn and holds until the next update
      std::span<const canvas_draw> update(scene& s, const glm::vec2& view_size, const texture_lookup& textures, const font_lookup& fonts = {});

      /// once a frame, before update, with the pointer where it is over the picture and
      ///  nothing where it is not over it, or the scene is not playing: no button is then
      ///  under it or held. it is asked against what the last update laid out
      const pointed& point(const opt<pointer>& at);
      const pointed& pointing() const { return pointer_now; }

      /// the elements of a canvas as last laid out, in the order they are drawn: a later
      ///  one is over an earlier. empty for an object that is no canvas, or not drawn
      std::span<const placed_element> elements_of(natural_t canvas_object) const;

      /// for whoever edits: the topmost element of any kind at a point of the picture,
      ///  which is in the picture's pixels from its top left, and an element by its
      ///  object. nothing where there is none, or it is not drawn
      opt<found_element> element_at(const glm::vec2& picture_point) const;
      opt<found_element> find_element(natural_t object) const;
      /// a point of the picture as a point of a canvas, in the canvas's units from its
      ///  bottom left, and back. the two places the screen comes into a canvas: a canvas
      ///  in the world answers these another way and nothing that asks them changes.
      ///  nothing for an object that is no canvas, or one not drawn
      opt<glm::vec2> to_canvas(natural_t canvas, const glm::vec2& picture_point) const;
      opt<glm::vec2> to_picture(natural_t canvas, const glm::vec2& canvas_point) const;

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
        /// where it was in the picture when it was last walked: what a point of the
        ///  picture is turned into a point of the canvas by
        ui_canvas_component placed = {};
      };

      struct drawn_canvas {
        int32_t order = 0;
        canvas_draw draw = {};
      };

      ostd::unordered_map<natural_t, kept_canvas> kept = {};
      ostd::vector<drawn_canvas> drawn = {};
      ostd::vector<canvas_draw> frame = {};
      /// a text's glyphs between being laid out and being written as triangles
      ostd::vector<placed_glyph> glyphs = {};
      /// the canvases as last drawn, the one on top last, and the picture's size then
      ostd::vector<natural_t> order = {};
      glm::vec2 last_view_size{ 0.f };
      pointed pointer_now = {};
      bool pointer_was_down = false;
      uint64_t updates = 0;
      uint64_t next_revision = 1;
      canvas_counts last_counts = {};
    };

  }  // namespace gui
}  // namespace other

#endif  // OTHER_SCENE_GUI_SCENE_CANVASES_HPP
