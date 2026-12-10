#include "shader-modules/camera.glsl"
#include "shader-modules/basic-material.glsl"
#include "shader-modules/simulation-environment.glsl"
#include "shader-modules/basic-lighting.glsl"
#include "shader-modules/fog.glsl"
#include "shader-modules/scene-lighting.glsl"
#include "shader-modules/surface-lighting.glsl"

in vec3 world_normal;
in vec3 world_tangent;
in vec3 world_position;

/// the lit picture and the part of it that is the sky's mirror image, as the shading
/// pass writes them: a is 1 where what the screen mirrors may take the sky's place
layout (location = 0) out vec4 frag_color;
layout (location = 1) out vec4 frag_sky_mirror;

/// how much of the sky's light reaches each place past what is near it on the screen,
/// where the pipeline makes it (OE_screen_occlusion_made above a half)
uniform sampler2D OE_screen_occlusion;
uniform float OE_screen_occlusion_made = 0.0;

/// the solid things whose material has a light function of its own, lit where they are
/// drawn: the one shader that shades the screen has no material and cannot ask it. the
/// geometry pass wrote them unlit and black, and this is drawn over that at their depth
void main() {
  oe_surface s = oe_surface_of(world_normal, world_tangent, world_position);
  if (material_cut_away(s.alpha) || material_dithered_away(s.alpha)) {
    discard;
  }

  float reaches = OE_screen_occlusion_made > 0.5 ? texture(OE_screen_occlusion, gl_FragCoord.xy / vec2(textureSize(OE_screen_occlusion, 0))).r : 1.0;
  vec3 sky_mirror;
  vec4 lit = oe_lit_surface(s, world_normal, world_tangent, world_position, max(s.occlusion, 0.0) * reaches, sky_mirror);
  float fog = oe_fog_cover(camera_position.xyz, world_position);
  frag_color = vec4(oe_fogged(lit.rgb + s.emission, fog), 1.0);
  frag_sky_mirror = vec4(sky_mirror * (1.0 - fog), s.lit && s.mirror > 0.0 ? 1.0 : 0.0);
}
