layout(std140) uniform simulation_environment_buffer {
  /// unit vector TO sun, w = angular radius
  vec4 sun_direction;
  // rgb = radiance, w = intensity scale
  vec4 sun_color;
  vec4 ambient_color;
  // rgb, w = turbidity
  vec4 zenith_color;
  vec4 horizon_color;
  vec4 ground_color;
  vec4 world_min;  //< xyz = AABB min
  vec4 world_max;  //< xyz = AABB max, w = exposure
};

vec3 world_extent() {
  return world_max.xyz - world_min.xyz;
}

/// the sky's colour along a direction, without the sun. spread is how far the look is
/// smeared: 0 is the sky as it is seen, 1 so far that only up and down are left of it,
/// which is what a rough surface mirrors. the line between sky and ground is never a
/// step, which on a faceted thing showed as one facet light and the next dark
vec3 oe_sky_color(vec3 dir, float spread) {
  float up = normalize(dir).y;
  float climb = mix(pow(clamp(up, 0.0, 1.0), 0.5), 0.5, spread);
  vec3 sky = mix(horizon_color.rgb, zenith_color.rgb, climb);

  /// the ground lightens towards the horizon as the sky does
  float near_horizon = pow(1.0 - clamp(-up, 0.0, 1.0), 8.0) * (1.0 - spread);
  vec3 ground = mix(ground_color.rgb, horizon_color.rgb, 0.5 * near_horizon);

  float edge = mix(0.01, 1.0, spread);
  return mix(ground, sky, smoothstep(-edge, edge, up));
}

/// the sky's picture, where a scene's sky has one: the whole sky laid flat, its top row
/// straight up and its middle over -z, where a camera looks to begin with. x is 1 when there is one, y how far it is turned about up in radians, z how
/// strong it is drawn, w the level of it whose texels are a pixel's size
uniform sampler2D OE_sky_map;
uniform vec4 OE_sky_picture;

/// where a direction is in a picture of the whole sky: x across from 0 to 1, y down from
/// straight up. turn is how far the picture is turned about up, in radians
vec2 oe_sky_place(vec3 dir, float turn) {
  vec3 d = normalize(dir);
  /// straight up and down have no way round
  float about = abs(d.x) + abs(d.z) > 1e-6 ? atan(d.z, d.x) : 0.0;
  return vec2(fract((about + turn) / 6.28318530718 + 0.75), acos(clamp(d.y, -1.0, 1.0)) / 3.14159265359);
}

/// the picture at a place of it, as it is before it is dimmed. level is how coarse it is
/// read: 0 is the picture, each one more twice as coarse
vec3 oe_sky_picture_at(vec2 place, float level) {
  /// its top and bottom rows are not blended with each other
  float edge = min(0.5 * exp2(level) / float(textureSize(OE_sky_map, 0).y), 0.5);
  place.y = clamp(place.y, edge, 1.0 - edge);
  return textureLod(OE_sky_map, place, level).rgb;
}

vec3 oe_sky_picture(vec3 dir) {
  return oe_sky_picture_at(oe_sky_place(dir, OE_sky_picture.y), OE_sky_picture.w) * OE_sky_picture.z;
}

/// the sky's light as the pipeline keeps it (sky-light.comp writes it, scene-lighting.glsl
/// reads it): the sky laid flat as its picture is, each slice more blurred than the one
/// before, as a surface of a roughness from this to 1 mirrors it, and in the last slice the
/// light from all round. a smoother surface mirrors the sky itself. kSkyLightSmoothest
/// (renderer/sky_light.hpp)
const float OE_SKY_SMOOTHEST = 0.25;

/// the sky as the background shows it: its picture, or its colour and the sun's disk with
/// its glare. a picture has its own sun in it
vec3 oe_sky_radiance(vec3 dir) {
  if (OE_sky_picture.x > 0.5) {
    return oe_sky_picture(dir);
  }
  // sun_direction.w = angular radius in radians
  float cd = dot(normalize(dir), normalize(sun_direction.xyz));
  float radius = max(sun_direction.w, 1e-3);
  float disk = smoothstep(cos(radius * 2.0), cos(radius), cd);
  float glare = pow(max(cd, 0.0), 180.0) * 0.25;

  return oe_sky_color(dir, 0.0) + sun_color.rgb * sun_color.w * (disk * 8.0 + glare);
}

vec3 oe_sky_irradiance_up(vec3 world_pos) {
  /// how high in the world, by the volume's height but from the world's own zero: measured
  /// from the volume's floor it would change as the volume follows the camera up and down
  float h = clamp(0.5 + world_pos.y / max(world_extent().y, 1e-3), 0.0, 1.0);
  
  vec3  dome = mix(horizon_color.rgb, zenith_color.rgb, 0.5 + 0.5 * h);
  vec3  sun  = sun_color.rgb * sun_color.w * max(sun_direction.y, 0.0) * (1.0 - cos(sun_direction.w));
  vec3  haze = horizon_color.rgb * (1.0 - h) * 0.25;
  return (dome + sun + haze);
}

vec3 oe_world_to_volume(vec3 p) {
  return clamp((p - world_min.xyz) / world_extent(), vec3(0.0), vec3(1.0));
}

ivec3 oe_world_to_voxel(vec3 world_pos, ivec3 dim) {
  return ivec3(oe_world_to_volume(world_pos) * vec3(dim));
}

vec3 oe_voxel_to_world(ivec3 voxel, ivec3 dim) {
  vec3 uvw = (vec3(voxel) + 0.5) / vec3(dim);
  return world_min.xyz + uvw * world_extent();
}

vec3 oe_voxel_size(ivec3 dim) {
  return world_extent() / vec3(dim);
}