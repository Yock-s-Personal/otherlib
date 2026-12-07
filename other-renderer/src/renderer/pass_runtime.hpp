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