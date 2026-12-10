#include "shader-modules/basic-deferred-shading-fragment.glsl"

in vec2 frag_tex_coords;

layout (location = 0) out vec4 frag_color;
/// rgb is the part of frag_color that is the sky's mirror image, a is 1 where a surface is
/// lit: a pipeline that puts what the screen mirrors in its place keeps it, another does
/// not attach it
layout (location = 1) out vec4 frag_sky_mirror;

/// what the view has where nothing is drawn: a colour in rgb where a is 1, the sky where a is 0
uniform vec4 OE_view_clear;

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
    vec3 sky = OE_view_clear.a > 0.5 ? OE_view_clear.rgb : oe_fogged(oe_sky_radiance(dir) * world_max.w, oe_fog_sky_cover(camera_position.xyz, dir));
    frag_color = vec4(sky, 1.0);
    frag_sky_mirror = vec4(0.0);
  } else {
#endif
    /// what is near a place on the screen shuts out some of the sky's light, as what its
    /// material says does
    float reaches = OE_screen_occlusion_made > 0.5 ? texture(OE_screen_occlusion, frag_tex_coords).r : 1.0;
    /// an occlusion under 0 is an unlit surface: its colour came with what it gives off
    vec3 sky_mirror = vec3(0.0);
    vec3 lit = emissive_occlusion.a < 0.0 ? vec3(0.0) : calculate_lighting(albedo.rgb, position, normal, albedo.a, normal_metal.a, emissive_occlusion.a * reaches, placed.a < 0.5 ? 0.0 : 1.0, sky_mirror).rgb;
    /// the fog before a surface hides its light, and as much of the part of it that is
    /// the sky's mirror image: what puts the screen's in its place takes out what is here
    float fog = oe_fog_cover(camera_position.xyz, position);
    frag_color = vec4(oe_fogged(lit + emissive_occlusion.rgb, fog), 1.0);
    frag_sky_mirror = vec4(sky_mirror * (1.0 - fog), emissive_occlusion.a < 0.0 ? 0.0 : 1.0);
#ifndef COOL_SKY_EFFECT
  }
#endif
}