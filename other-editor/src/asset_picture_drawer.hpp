/**
 * \file asset_picture_drawer.hpp
 * draws the small pictures the asset browser shows of materials and models: a material on
 * the ball the material editor shows one on, a model whole, each by the scene's own
 * pipeline into a view of its own and then copied small. a picture is one more drawing in
 * a frame, so no frame has two: none is drawn in a frame the material editor's ball is
 * drawn in, nor while the scene plays, nor while the engine's work in a frame is more than
 * the frame rate allows
 **/
#ifndef OTHER_EDITOR_ASSET_PICTURE_DRAWER_HPP
#define OTHER_EDITOR_ASSET_PICTURE_DRAWER_HPP

#include "core/defines.hpp"

#include "renderer/camera.hpp"

#include "services/asset_picture.hpp"
#include "services/off_frame_cache.hpp"

namespace other {

  class driver;
  class material_preview;
  struct editor_services;

  class asset_picture_drawer {
   public:
    /// the side of a picture, in pixels
    static constexpr int32_t kSide = 128;

    /// when the pipeline that draws scenes is there, and before it goes
    void pipeline_loaded(driver& host);
    void pipeline_unloaded(driver& host);

    /// once a frame, after the frame has begun and the ball had its turn: finishes one
    ///  picture when the frame has room for it
    void frame(driver& host, editor_services& editor, bool ball_drawn);

    /// whether this frame has room for a picture, as frame worked it out
    bool has_room() const { return room; }
    /// draws what was read of a file and gives its picture. the cache calls it
    finished_picture finish(driver& host, editor_services& editor, material_preview& ball, prepared_picture& made);

    void stop(driver& host);

   private:
    natural_t view_id = 0;
    bool room = false;
    bool drawn_this_frame = false;
    /// what a frame's work may be before a picture is put off: none for no limit
    float allowed_ms = 0.f;
    camera eye;
  };

}  // namespace other

#endif  // OTHER_EDITOR_ASSET_PICTURE_DRAWER_HPP
