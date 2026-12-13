/**
 * \file renderer/frame_binding_registry.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_FRAME_BINDING_REGISTRY_HPP
#define OTHER_RENDERER_RENDERER_FRAME_BINDING_REGISTRY_HPP

#include "gpu_resource/renderer_resource.hpp"
#include "renderer/resource_tag.hpp"

namespace other {

  struct render_data;
  class render_pipeline;

  using per_frame_producer_fn = std::function<void(render_pipeline&, const render_data&, resource_handle)>;

  struct frame_producer {
    per_frame_producer_fn fill;
    /// what it sends is a view's own, sent for every view drawn. false: it is the same
    ///  for every view of a frame, and sent once
    bool every_view = false;
  };

  /// whether a pipeline that last sent the filling 'sent' of a frame's own data has yet to
  ///  send 'filling' (render_data::filling). one that is not said is never taken as sent
  constexpr bool frame_data_unsent(const natural_t filling, const natural_t sent) {
    return filling == 0 || filling != sent;
  }

  class frame_binding_registry {
   public:
    /// what every view of a frame has alike (its instances, its poses): sent to the card
    ///  once, however many cameras the frame is drawn from
    void register_per_frame(resource_tag, per_frame_producer_fn);
    /// what a view has of its own (its camera, the lights as it shadows them)
    void register_per_view(resource_tag, per_frame_producer_fn);

    /// nullptr: none is registered for the tag
    const frame_producer* find(resource_tag) const;

   private:
    void add(resource_tag, per_frame_producer_fn, bool every_view);

    ostd::map<resource_tag, frame_producer> producers;
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_FRAME_BINDING_REGISTRY_HPP