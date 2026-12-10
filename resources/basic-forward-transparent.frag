#include "shader-modules/camera.glsl"
#include "shader-modules/basic-material.glsl"
#include "shader-modules/simulation-environment.glsl"
#include "shader-modules/basic-lighting.glsl"
#include "shader-modules/fog.glsl"
#include "shader-modules/scene-lighting.glsl"

in vec3 world_normal;
in vec3 world_tangent;
in vec3 world_position;
flat in int OE_instance_flags;

layout (location = 0) out vec4 OE_summed_color;
layout (location = 1) out float OE_summed_cover;

/// forward-lit transparency: the same calculate_lighting as the deferred resolve, run per
/// fragment straight from the material, with authored opacity (material x texture x tint,
/// already folded into the packed base_color). nothing is laid over anything here: every
/// see-through surface over a pixel adds its colour, weighted by how much it covers and
/// by how near it is, and adds to how much of what is behind is covered; a pass after this
/// makes the picture of the two sums. so the order surfaces are drawn in does not matter
void main() {
  oe_surface s = oe_surface_of(world_normal, world_tangent, world_position);
  if (material_cut_away(s.alpha)) {
    discard;
  }

  vec4 lit = s.lit ? calculate_lighting(s.color, world_position, s.normal, s.roughness, s.metalness, max(s.occlusion, 0.0), (OE_instance_flags & 1) == 0 ? 1.0 : 0.0) : vec4(s.color, 0.0);
  lit.rgb += s.emission;
  /// the fog before a see-through surface hides it as it hides a solid one
  lit.rgb = oe_fogged(lit.rgb, oe_fog_cover(camera_position.xyz, world_position));
  /// what the surface mirrors is seen however clear it is: glass at a slant is a mirror
  float cover = clamp(mix(s.alpha, 1.0, lit.a), 0.0, 0.999);

  /// a nearer surface counts for more in the colour, as it would laid over a farther one
  float nearness = 1.0 - gl_FragCoord.z;
  float weight = clamp(cover * max(1e-2, 3e3 * nearness * nearness * nearness), 1e-2, 3e3);
  OE_summed_color = vec4(lit.rgb * cover, cover) * weight;

  /// what is left uncovered multiplies from surface to surface, which as a sum is its log
  OE_summed_cover = -log(1.0 - cover);
}
