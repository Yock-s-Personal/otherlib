#include "shader-modules/camera.glsl"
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

void main() {
  oe_surface s = oe_surface_of(world_normal, world_tangent, world_position);

  if (material_cut_away(s.alpha)) {
    discard;
  }

  /// the gbuffer keeps one surface a pixel: a see-through one is dithered into it
  if (material_dithered_away(s.alpha)) {
    discard;
  }

  OE_gbuff_position = vec4(world_position, s.shadowed ? 1.0 : 0.0);
  /// metalness rides normal.a the same way roughness rides albedo.a; every other reader of
  /// this target consumes .xyz only
  OE_gbuff_normal = vec4(s.normal, s.metalness);
  OE_gbuff_albedo.rgb = s.color;
  /// roughness rides albedo.a into the shading pass (formerly specular_reflect; the pass
  /// already treats .a as a scalar shading factor)
  OE_gbuff_albedo.a = s.roughness;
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
#ifdef OE_SURFACE_OWN_LIGHT
  /// a surface with a light function of its own is lit by the pass that draws it after
  /// the shading: here it is unlit and black
  OE_gbuff_emissive = vec4(0.0, 0.0, 0.0, -1.0);
#else
  OE_gbuff_emissive = s.lit ? vec4(s.emission, max(s.occlusion, 0.0)) : vec4(s.color + s.emission, -1.0);
#endif
}