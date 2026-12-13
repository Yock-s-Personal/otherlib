/// for a pass that lights a surface where it draws it. after basic-material.glsl and
/// scene-lighting.glsl

/// a shader with this line runs a surface's own light function, where its file has one
#pragma oe_surface_light

/// the light a surface sends to the eye, as calculate_lighting gives it. an unlit one is
/// its colour. sky_mirror is the part of rgb that is the mirror image of what is round it
vec4 oe_lit_surface(oe_surface s, vec3 surface_normal, vec3 tangent, vec3 world_position, float occlusion, out vec3 sky_mirror) {
  sky_mirror = vec3(0.0);
  if (!s.lit) {
    return vec4(s.color, 0.0);
  }
#ifdef OE_SURFACE_LIGHT
  OE_lit_at = oe_point_of(surface_normal, tangent, world_position);
  OE_lit_surface = s;
#endif
  vec4 lit = calculate_lighting(s.color, world_position, s.normal, s.roughness, s.metalness, occlusion, s.shadowed ? 1.0 : 0.0, sky_mirror);
  /// as much of the mirror image as the surface says
  float mirror = clamp(s.mirror, 0.0, 1.0);
  lit.rgb -= sky_mirror * (1.0 - mirror);
  sky_mirror *= mirror;
  lit.a *= mirror;
  return lit;
}
