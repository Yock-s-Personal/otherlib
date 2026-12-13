/// a camera's depth of field, where a pass takes it over the lit picture. what is spread
/// is made at half the picture's size (depth-of-field.frag), its fourth number how many of
/// the picture's pixels a place is spread: under half a pixel a place is the lit picture's
/// own, from two pixels it is what was spread, so that what is sharp loses nothing

vec3 oe_focused(sampler2D focused, vec3 sharp, vec2 at) {
  vec4 spread = textureLod(focused, at, 0.0);
  return mix(sharp, spread.rgb, smoothstep(0.5, 2.0, spread.a));
}
