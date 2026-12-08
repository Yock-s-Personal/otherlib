/// gpu::light, four rows of four numbers
struct light {
  vec4 position;    // where a point or a spot light is
  vec4 direction;   // towards a directional light; the way a spot light shines
  vec4 color;       // rgb, as strong as it is
  float range;      // where a point or a spot light has come to nothing
  float cone_edge;  // a spot light's: the cosine of half its cone's width
  float cone_scale; // one over (the cosine of half its full-strength part - cone_edge)
  float type;       // gpu::light constants: 1 - point, 2 - directional, 3 - spot
};

layout (std430) readonly buffer light_buffer {
  light lights[];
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

/// how much of the sun a place is hidden from, 0 to 1
float calculate_direction_light_shadow(vec3 world_position, vec3 world_normal) {
  vec3 normal = normalize(world_normal);
  float facing = clamp(dot(normal, normalize(OE_sun_dir)), 0.0, 1.0);

  /// the place is looked up a little off its own surface, by about a texel of the map
  /// and more the more the surface slants from the sun: a surface must not shade itself.
  /// how wide a texel is in the world is read off the matrix, whose rows are of length
  /// one over half the map's width
  vec2 texel = 1.0 / vec2(textureSize(OE_shadow_map, 0));
  float world_per_texel = 2.0 * texel.x / length(vec3(OE_light_space_matrix[0][0], OE_light_space_matrix[1][0], OE_light_space_matrix[2][0]));
  vec3 lifted = world_position + normal * world_per_texel * (1.0 + 2.0 * (1.0 - facing));

  vec4 light_space_position = OE_light_space_matrix * vec4(lifted, 1.0);
  vec3 proj_coords = light_space_position.xyz / light_space_position.w * 0.5 + 0.5;

  /// off the map there is nothing to say a place is shaded
  if (proj_coords.z > 1.0 || any(lessThan(proj_coords.xy, vec2(0.0))) || any(greaterThan(proj_coords.xy, vec2(1.0)))) {
    return 0.0;
  }

  const float bias = 0.0003;
  float shadow = 0.0;
  for (int x = -2; x <= 2; ++x) {
    for (int y = -2; y <= 2; ++y) {
      float pcf_depth = texture(OE_shadow_map, proj_coords.xy + vec2(x, y) * texel).r;
      shadow += proj_coords.z - bias > pcf_depth ? 1.0 : 0.0;
    }
  }
  return shadow / 25.0;
}