/// a surface of this pass may ask what is behind it: basic-material.glsl has it by this
#define OE_SEES_BEHIND 1

#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"
#include "shader-modules/basic-material.glsl"
#include "shader-modules/simulation-environment.glsl"
#include "shader-modules/basic-lighting.glsl"
#include "shader-modules/fog.glsl"
#include "shader-modules/scene-lighting.glsl"
#include "shader-modules/surface-lighting.glsl"

in vec3 world_normal;
in vec3 world_tangent;
in vec3 world_position;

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

  vec3 sky_mirror;
  vec4 lit = oe_lit_surface(s, world_normal, world_tangent, world_position, max(s.occlusion, 0.0), sky_mirror);
  lit.rgb += s.emission;
  /// the fog before a see-through surface hides it as it hides a solid one
  lit.rgb = oe_fogged(lit.rgb, oe_fog_cover(camera_position.xyz, world_position));
  /// what the surface mirrors is seen however clear it is: glass at a slant is a mirror
  float cover = clamp(mix(s.alpha, 1.0, lit.a), 0.0, 0.999);

#ifdef OE_SURFACE_FRAGMENT
  /// a surface that bends what is behind it, or colours it, shows the solid scene itself
  /// where it does not cover it, and so covers the pixel whole
  if (OE_scene_behind_made > 0.5 && (s.bend != 0.0 || s.through != vec3(1.0))) {
    vec2 size = vec2(textureSize(OE_scene_behind, 0));
    vec2 screen = gl_FragCoord.xy / size;
    float here = -(view_matrix * vec4(world_position, 1.0)).z;
    /// against the way the normal leans on the screen, as a ray into glass turns. by less
    /// the farther the surface is, as all things look smaller, and by nothing where what
    /// is behind touches it
    vec2 lean = (mat3(view_matrix) * s.normal).xy * vec2(size.y / size.x, 1.0);
    float apart = clamp(oe_scene_behind_at(screen) - here, 0.0, 1.0);
    vec2 shifted = clamp(screen - lean * s.bend * apart / max(here, 1.0), 0.5 / size, 1.0 - 0.5 / size);
    /// what is there stands before the surface: it is not seen through it
    if (oe_scene_behind_at(shifted) < here) {
      shifted = screen;
    }
    lit.rgb = mix(texture(OE_scene_behind, shifted).rgb * s.through, lit.rgb, cover);
    cover = 0.999;
  }
#endif

  /// a nearer surface counts for more in the colour, as it would laid over a farther one
  float nearness = 1.0 - gl_FragCoord.z;
  float weight = clamp(cover * max(1e-2, 3e3 * nearness * nearness * nearness), 1e-2, 3e3);
  OE_summed_color = vec4(lit.rgb * cover, cover) * weight;

  /// what is left uncovered multiplies from surface to surface, which as a sum is its log
  OE_summed_cover = -log(1.0 - cover);
}
