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
    /// what its draws are tested against, said once when the pipeline is built
    cull_against cull = cull_against::NOTHING;
    /// it draws the sun's shadow map: run once a cascade, each into its part of the texture
    bool sun_shadow = false;
    /// it draws the lamps' shadow maps: run once a lamp that has one, each into its part
    bool light_shadow = false;
    /// it makes the sky's light: run when the sky is another one, and not otherwise
    bool sky_light = false;
    /// the samplers of the sky's light it binds. one it does not is given a cube at a
    ///  unit of its own: left at unit 0 beside a sampler of another kind, the graphics
    ///  API refuses the draw
    bool reads_sky_cube = false;
    bool reads_sky_round_cube = false;
    /// it takes a face of a reflection probe from the picture: run in a view that is one
    bool probe_capture = false;
    /// it makes a probe's light from its six faces: run after the sixth is taken
    bool probe_light = false;
    /// it binds the probes' light. one that does not has its samplers pointed at a unit
    ///  of their own, as the sky's are
    bool reads_probe_cubes = false;
    /// it makes the light of a probe of the grid: run after the sixth face of one is taken
    bool grid_light = false;
    /// it binds the grid's light
    bool reads_grid_cubes = false;
  };

}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_PASS_RUNTIME_HPP