#include "shader-modules/basic-deferred-shading-fragment.glsl"

in vec2 frag_tex_coords;

out vec4 frag_color;

// #define COOL_SKY_EFFECT

void main() {
  vec4 albedo = texture(OE_gbuff_albedo, frag_tex_coords);        
  vec4 normal_metal = texture(OE_gbuff_normal, frag_tex_coords);
  vec3 normal = normal_metal.rgb;
  vec4 placed = texture(OE_gbuff_position, frag_tex_coords);
  vec3 position = placed.rgb;
  vec4 emissive_occlusion = texture(OE_gbuff_emissive, frag_tex_coords);

#ifndef COOL_SKY_EFFECT
  if (dot(normal, normal) < 0.5) {
    vec3 dir  = oe_view_ray(frag_tex_coords);
    frag_color = vec4(oe_sky_radiance(dir) * world_max.w, 1.0);
  } else {
#endif
    /// what is near a place on the screen shuts out some of the sky's light, as what its
    /// material says does
    float reaches = OE_screen_occlusion_made > 0.5 ? texture(OE_screen_occlusion, frag_tex_coords).r : 1.0;
    /// an occlusion under 0 is an unlit surface: its colour came with what it gives off
    vec3 lit = emissive_occlusion.a < 0.0 ? vec3(0.0) : calculate_lighting(albedo.rgb, position, normal, albedo.a, normal_metal.a, emissive_occlusion.a * reaches, placed.a < 0.5 ? 0.0 : 1.0).rgb;
    frag_color = vec4(lit + emissive_occlusion.rgb, 1.0);
#ifndef COOL_SKY_EFFECT
  }
#endif
}