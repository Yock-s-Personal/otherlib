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
    };

    class scene_canvases {
     public:
      /// once a frame, with the size of the picture the game's UI is drawn in. what it
      ///  gives is in the order the canvases are drawn and holds until the next update
      std::span<const canvas_draw> update(scene& s, const glm::vec2& view_size, const texture_lookup& textures, const font_lookup& fonts = {});

      /// the elements of a canvas as last laid out, in the order they are drawn: a later
      ///  one is over an earlier. empty for an object that is no canvas, or not drawn
      std::span<const placed_element> elements_of(natural_t canvas_object) const;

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
      uint64_t updates = 0;
      uint64_t next_revision = 1;
      canvas_counts last_counts = {};
    };

  }  // namespace gui
}  // namespace other

#endif  // OTHER_SCENE_GUI_SCENE_CANVASES_HPP
