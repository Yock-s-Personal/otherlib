/**
 * \file animation_graph_preview.hpp
 * the picture of the animation graph that is being edited, on a model: one more drawing
 * by the scene's own pipeline into a texture of its own, as the material's ball is. while
 * a game plays and a selected object runs the graph it is that object as the game has it;
 * otherwise it is the editor's copy of the graph played on its own, on the model that was
 * picked for it. it is drawn only while a window shows it, and then in every frame in
 * which what it shows moves
 **/
#ifndef OTHER_EDITOR_ANIMATION_GRAPH_PREVIEW_HPP
#define OTHER_EDITOR_ANIMATION_GRAPH_PREVIEW_HPP

#include <chrono>
#include <string>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "model/pose.hpp"
#include "renderer/camera.hpp"

namespace other {

  class asset_handler;
  class driver;
  class model_source;
  class renderer_backend;
  struct animation_clip;
  struct editor_services;

  class animation_graph_preview {
   public:
    /// when the pipeline that draws scenes is there, and before it goes
    void pipeline_loaded(driver& host);
    void pipeline_unloaded(driver& host);

    /// once a frame, after the frame has begun and before the views are drawn. true when
    ///  the picture was drawn in this frame
    bool draw(driver& host, editor_services& editor);

    /// lets what it holds and the view go. before the renderer does
    void stop(driver& host);

   private:
    /// the model that was picked, held for as long as it is the one shown
    void hold_model(asset_handler& assets, const std::string& model_path);
    void release_model(asset_handler* assets);
    void release_clips(asset_handler* assets);
    /// a clip a state names in a file of its own: loaded for the preview and held by it
    const animation_clip* file_clip(asset_handler& assets, const renderer_backend& backend, const filepath& graph_file, const std::string& from_the_graph);

    natural_t view_id = 0;
    /// the view's texture the last picture was drawn into: another after the window
    ///  changed size, with no picture in it
    natural_t drawn_into = 0;
    /// what the last picture was of, so that one that is held is not drawn again
    const model_source* drawn_model = nullptr;
    uint64_t drawn_revision = 0;
    camera eye;

    std::string held_path;
    natural_t held_model = 0;
    std::string held_why;
    /// by the path the graph names each by, for the graph's file they were held for. 0
    ///  for one that could not be held: it is not tried again each frame
    ostd::unordered_map<std::string, natural_t> held_clips;
    filepath held_for;

    /// the preview's own clock is the editor's and not a game's
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    pose made;
    ostd::vector<glm::mat4> palette;
  };

}  // namespace other

#endif  // OTHER_EDITOR_ANIMATION_GRAPH_PREVIEW_HPP
