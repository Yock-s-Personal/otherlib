/**
 * \file material_preview.hpp
 * the picture of the material that is being edited, on a ball: one more drawing by the
 * scene's own pipeline, with a ball, the sky and a camera that are the editor's, into a
 * texture of its own. it is drawn only on a frame in which what it shows changed and a
 * window is showing it, and never more than once a frame
 **/
#ifndef OTHER_EDITOR_MATERIAL_PREVIEW_HPP
#define OTHER_EDITOR_MATERIAL_PREVIEW_HPP

#include "core/defines.hpp"

#include "renderer/camera.hpp"

namespace other {

  class driver;
  struct material_preview_state;

  class material_preview {
   public:
    /// what the copy being edited is registered with the renderer as. it is no file's
    static natural_t material_handle();

    /// when the pipeline that draws materials is there, and before it goes
    void pipeline_loaded(driver& host);
    void pipeline_unloaded(driver& host);

    /// once a frame, after the frame has begun and before the views are drawn
    void draw(driver& host, material_preview_state& state);

    /// lets the ball and the view go. before the renderer does
    void stop(driver& host);

   private:
    bool make_ball();

    natural_t view_id = 0;
    bool ball_made = false;
    /// the view's texture the last picture was drawn into: another after the window
    ///  changed size, with no picture in it
    natural_t drawn_into = 0;
    camera eye;
  };

}  // namespace other

#endif  // OTHER_EDITOR_MATERIAL_PREVIEW_HPP
