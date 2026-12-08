/**
 * \file renderer/render_executor_registry.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_RENDER_EXECUTOR_REGISTRY_HPP
#define OTHER_RENDERER_RENDERER_RENDER_EXECUTOR_REGISTRY_HPP

#include "renderer/render_graph.hpp"
#include "renderer/view_culling.hpp"

namespace other {

  struct pipeline_pass_definition;
  struct render_data;
  class render_pipeline;

  using executor_factory_fn = std::function<render_graph::pass_executor(const pipeline_pass_definition&, render_pipeline*)>;
  /// whether a pass has nothing to draw this frame. one that says so is not begun: its
  ///  framebuffer is not bound and its shader is given nothing
  using pass_idle_fn = std::function<bool(const render_data&)>;

  class render_executor_registry {
   public:
    natural_t register_executor(std::string_view name, executor_factory_fn fn);
    executor_factory_fn find(std::string_view name) const;

    /// for an executor that is registered: asked each frame before its pass is begun
    void register_idle_check(std::string_view name, pass_idle_fn fn);
    /// nullptr for an executor that always has its pass begun
    pass_idle_fn find_idle_check(std::string_view name) const;

    /// for an executor that draws the scene for something other than the camera
    void register_cull_volume(std::string_view name, cull_against against);
    /// the camera's view for an executor that has said nothing
    cull_against find_cull_volume(std::string_view name) const;
    ostd::vector<std::string> known_executors() const;

   private:
    ostd::map<natural_t, std::string> debug_names;
    ostd::map<natural_t, executor_factory_fn> factories;
    ostd::map<natural_t, pass_idle_fn> idle_checks;
    ostd::map<natural_t, cull_against> cull_volumes;
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_RENDER_EXECUTOR_REGISTRY_HPP