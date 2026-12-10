/// gpu::light, four rows of four numbers
struct oe_scene_light {
  vec4 position;    // where a point or a spot light is
  vec4 direction;   // towards a directional light; the way a spot light shines. w: one more than which shadow map is its own, 0 for none
  vec4 color;       // rgb, as strong as it is
  float range;      // where a point or a spot light has come to nothing
  float cone_edge;  // a spot light's: the cosine of half its cone's width
  float cone_scale; // one over (the cosine of half its full-strength part - cone_edge)
  float type;       // gpu::light constants: 1 - point, 2 - directional, 3 - spot
};

layout (std430) readonly buffer light_buffer {
  oe_scene_light lights[];
};

uniform mat4 OE_light_space_matrix;
uniform vec3 OE_light_position;
uniform vec3 OE_sun_dir;
uniform int OE_num_lights;

uniform sampler2D OE_shadow_map;

/// how much of a lamp's light is left at a distance. its colour is what it gives one unit
/// away; from there it falls by the square of the distance, and it is brought to nothing
/// at its range. nearer than 0.1 it grows no further
float oe_light_falloff(float dist, float range) {
  float part = dist / range;
  float left = clamp(1.0 - part * part * part * part, 0.0, 1.0);
  return left * left / max(dist * dist, 0.01);
}

/// how much of a spot light reaches a place, by the way from the light to it: all of it
/// inside the cone's full-strength part, none past its edge
float oe_spot_cone(vec3 shines_along, vec3 from_light, float cone_edge, float cone_scale) {
  float inside = clamp((dot(normalize(shines_along), from_light) - cone_edge) * cone_scale, 0.0, 1.0);
  return inside * inside;
}
