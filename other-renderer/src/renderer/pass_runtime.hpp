/**
 * \file renderer/pass_runtime.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_PASS_RUNTIME_HPP
#define OTHER_RENDERER_RENDERER_PASS_RUNTIME_HPP

#include <cstdint>
#include <functional>
#include <vector>

#include "renderer/pipeline_definition.hpp"
#include "renderer/resource_tag.hpp"

namespace other {

  struct per_pass_binding_state {
    ostd::vector<resource_handle> per_frame_handles;
    struct draw_ring {
      resource_handle ring_buffer;  // GPU-side
      uint8_t* cpu_staging;         // CPU-side
      uint32_t capacity;
      uint32_t element_size;
      uint32_t stride;  // element_size aligned up to the required alignment for the buffer type
      uint32_t align;   // what a slice's start must be a multiple of
      uint32_t head;    // bytes consumed this frame
      uint32_t binding_point;
      uint32_t set;  // needed for some rendering apis, gl ignores, vk uses, dx12 uses sort of..., etc.
      /// where the slice of each draw being drawn begins. a draw's slice is bound whole, but
      ///  the next one begins where this draw's instances end, inside it
      ostd::vector<uint32_t> starts;
    };
    ostd::vector<draw_ring> per_draw_rings;
  };

  struct render_data;

  struct pass_runtime {
    natural_t pass_id;
    const pipeline_pass_definition* def;
    per_pass_binding_state state;
    /// set for a pass whose executor may have nothing to do: asked before it is begun
    std::function<bool(const render_data&)> idle = nullptr;
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_PASS_RUNTIME_HPP