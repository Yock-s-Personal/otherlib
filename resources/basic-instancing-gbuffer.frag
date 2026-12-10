#include "shader-modules/basic-material.glsl"

layout (location = 0) out vec4 OE_gbuff_albedo;
layout (location = 1) out vec4 OE_gbuff_normal;
/// a is 1 for a place a shadow may fall on, 0 for one of a thing that receives none
layout (location = 2) out vec4 OE_gbuff_position;
layout (location = 3) out float OE_gbuff_depth;
/// rgb is the light the surface gives off; a is how much of the light from all round reaches it
layout (location = 4) out vec4 OE_gbuff_emissive;
/// rg is how far across the picture the pixel moved in the frame, 1 the picture's width
/// and its height. a is 2 wherever something is drawn, which a cleared pixel never holds:
/// the sky has no pixel of its own in these targets, and by this a pass knows it
layout (location = 5) out vec4 OE_gbuff_moved;

/// how far the temporal anti-aliasing shifts this frame's picture (zw, 1 the picture's
/// width and its height): not a movement, and taken out of what is written of it
uniform vec4 OE_post_aliasing = vec4(2.0, 0.0, 0.0, 0.0);

in vec3 world_normal;
in vec3 world_tangent;
in vec3 world_position;
in vec4 clip_now;
in vec4 clip_before;
flat in int OE_instance_flags;

void main() {
  vec4 base_color = material_base_color();
  vec2 rough_metal = material_roughness_metalness();

  if (material_cut_away(base_color.a)) {
    discard;
  }

  /// screen-door transparency, for a material that leaves its alpha mode unsaid: authored
  /// opacity is base_color.a (material * texture). the deferred gbuffer keeps one surface
  /// per pixel, so coverage is dithered against a 4x4 bayer threshold instead of blended;
  /// SMAA downstream softens the pattern. alpha >= 1 never discards. a dithered surface
  /// still casts a whole shadow and fills its voxels (accepted POC limits).
  if (material_alpha_mode() == OE_ALPHA_AUTO && base_color.a < 1.0) {
    const float bayer[16] = float[16](
       0.0 / 16.0,  8.0 / 16.0,  2.0 / 16.0, 10.0 / 16.0,
      12.0 / 16.0,  4.0 / 16.0, 14.0 / 16.0,  6.0 / 16.0,
       3.0 / 16.0, 11.0 / 16.0,  1.0 / 16.0,  9.0 / 16.0,
      15.0 / 16.0,  7.0 / 16.0, 13.0 / 16.0,  5.0 / 16.0);
    ivec2 px = ivec2(gl_FragCoord.xy) & 3;
    if (base_color.a < bayer[px.y * 4 + px.x] + (0.5 / 16.0)) {
      discard;
    }
  }

  OE_gbuff_position = vec4(world_position, (OE_instance_flags & 1) == 0 ? 1.0 : 0.0);
  /// metalness rides normal.a the same way roughness rides albedo.a; every other reader of
  /// this target consumes .xyz only
  OE_gbuff_normal = vec4(material_normal(world_normal, world_tangent, world_position), rough_metal.y);
  OE_gbuff_albedo.rgb = base_color.rgb;
  /// roughness rides albedo.a into the shading pass (formerly specular_reflect; the pass
  /// already treats .a as a scalar shading factor)
  OE_gbuff_albedo.a = rough_metal.x;
  OE_gbuff_depth = gl_FragCoord.z;
  /// what was behind the camera the frame before has no place in the picture to have
  /// moved from
  vec2 moved = vec2(0.0);
  if (clip_now.w > 0.0 && clip_before.w > 0.0) {
    moved = (clip_now.xy / clip_now.w - clip_before.xy / clip_before.w) * 0.5 - OE_post_aliasing.zw;
  }
  OE_gbuff_moved = vec4(moved, 0.0, 2.0);
  /// an unlit surface takes no light: the shading pass is told so by an occlusion under 0,
  /// and is handed the surface's colour with what it gives off
  OE_gbuff_emissive = material_unlit() ? vec4(base_color.rgb + material_emission(), -1.0) : vec4(material_emission(), material_occlusion());
}