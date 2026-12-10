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
#include "core/ref.hpp"

#include "renderer/camera.hpp"

namespace other {

  class driver;
  class model_source;
  struct material_preview_state;
  struct render_data;

  class material_preview {
   public:
    /// what the copy being edited is registered with the renderer as. it is no file's
    static natural_t material_handle();

    /// when the pipeline that draws materials is there, and before it goes
    void pipeline_loaded(driver& host);
    void pipeline_unloaded(driver& host);

    /// once a frame, after the frame has begun and before the views are drawn. true when
    ///  the picture was drawn in this frame
    bool draw(driver& host, material_preview_state& state);

    /// the ball a material is shown on, made the first time it is asked for. null when it
    ///  could not be made
    ref<model_source> ball();
    /// what a scene with nothing said of its sky hands the renderer besides its things:
    ///  the clear day every scene starts with
    static void clear_day(render_data& data);

    /// lets the ball and the view go. before the renderer does
    void stop(driver& host);

   private:
    bool make_ball();

    natural_t view_id = 0;
    bool ball_made = false;
    /// the view's texture the last picture was drawn into: another after the window
    ///  changed size, with no picture in it
    natural_t drawn_into = 0;
    /// the renderer's count of changed shader files when the picture was drawn
    uint32_t drawn_at_shaders = 0;
    camera eye;
  };

}  // namespace other

#endif  // OTHER_EDITOR_MATERIAL_PREVIEW_HPP
