/// canonical scene lighting for material-driven passes: the deferred shading resolve and the
/// forward transparent pass compile this against the same light/environment data, so surfaces
/// shade identically on both paths. flat include convention (stb_include has no guards) - the
/// includer pulls in camera.glsl, simulation-environment.glsl, basic-lighting.glsl and
/// fog.glsl first.

uniform sampler3D OE_env_cubemap;
uniform sampler3D OE_voxel_tex;

vec3 oe_environment_ambient_color(vec3 amb_col, vec3 N) {
  float up = clamp(normalize(N).y * 0.5 + 0.5, 0.0, 1.0);
  return mix(ground_color.rgb, amb_col, up);
}

/// the sky's light, where the pipeline makes it (OE_sky_light_made above a half): a cube
/// whose levels are the sky as roughness 0 to 1 mirrors it, in even steps, and a cube of
/// the light from all round (sky-light.comp makes both)
uniform samplerCube OE_sky_cube;
uniform samplerCube OE_sky_round_cube;
uniform float OE_sky_light_made;
/// the cosine and sine of how far the sky's picture is turned
uniform vec2 OE_sky_turn;

/// a direction of the world, in the cubes
vec3 oe_sky_turned(vec3 d) {
  return vec3(d.x * OE_sky_turn.x - d.z * OE_sky_turn.y, d.y, d.x * OE_sky_turn.y + d.z * OE_sky_turn.x);
}

/// how strong the sky is drawn: a picture's own strength, a sky of three colours as it is
float oe_sky_strength() {
  return OE_sky_picture.x > 0.5 ? OE_sky_picture.z : 1.0;
}

/// the sky as a surface of a roughness mirrors it along a direction
vec3 oe_sky_mirrored(vec3 dir, float rough) {
  float most = float(max(textureQueryLevels(OE_sky_cube) - 1, 1));
  /// the roughness of the cube's first blurred level
  float first = 1.0 / most;
  vec3 blurred = textureLod(OE_sky_cube, oe_sky_turned(dir), max(rough, first) * most).rgb * oe_sky_strength();
  if (rough >= first) {
    return blurred;
  }

  /// smoother than that: the sky itself, a picture read as coarse as the shine of this
  /// roughness is wide. the cube's own first level is a few hundred texels a face, and
  /// a mirror would show a wide picture softer than the sky behind it
  vec3 sharp = oe_sky_color(dir, rough);
  if (OE_sky_picture.x > 0.5) {
    float wide = 4.0 * atan(rough * rough * 0.64) * float(textureSize(OE_sky_map, 0).x) / 6.28318530718;
    float level = max(max(log2(max(wide, 1.0)) - 1.0, 0.0), OE_sky_picture.w);
    sharp = oe_sky_picture_at(oe_sky_place(dir, OE_sky_picture.y), level) * OE_sky_picture.z;
  }
  return mix(sharp, blurred, clamp(rough / first * 2.0 - 1.0, 0.0, 1.0));
}

/// the reflection probes whose light is made: inside a probe's box, what was drawn from
/// its place stands in for the sky. the cubes are the sky's two over again, one of each a
/// probe (probe-light.comp makes them): what roughness 0 to 1 mirrors in even steps, and
/// the light from all round. kMostProbes in reflection_probes.hpp says how many
#define OE_MOST_PROBES 8
uniform samplerCubeArray OE_probe_cubes;
uniform samplerCubeArray OE_probe_round_cubes;
uniform int OE_probe_count;
/// the middle of a probe's box and how far inside its side its light gives way to the
/// sky's; from the middle to a side and which cube; where it was drawn from and its
/// strength
uniform vec4 OE_probe_place[OE_MOST_PROBES];
uniform vec4 OE_probe_box[OE_MOST_PROBES];
uniform vec4 OE_probe_from[OE_MOST_PROBES];

/// the probe a place is deepest inside the box of, and how much of its light the place
/// takes: none outside the box, all of it further in than the fade
float oe_probe_at(vec3 world_position, out int which) {
  which = 0;
  float most = 0.0;
  float taken = 0.0;
  for (int i = 0; i < OE_MOST_PROBES; ++i) {
    if (i >= OE_probe_count) {
      break;
    }
    vec3 inside = OE_probe_box[i].xyz - abs(world_position - OE_probe_place[i].xyz);
    float deep = min(inside.x, min(inside.y, inside.z));
    if (deep > most) {
      most = deep;
      which = i;
      taken = clamp(deep / max(OE_probe_place[i].w, 1e-4), 0.0, 1.0);
    }
  }
  return taken;
}

/// the way to read a probe's cube for what is seen along a direction from a place: toward
/// where the direction leaves the box, from where the probe was drawn. read along the
/// direction alone, a room's walls would be mirrored as if they were as far off as the sky
vec3 oe_probe_direction(int which, vec3 world_position, vec3 dir) {
  vec3 from_middle = world_position - OE_probe_place[which].xyz;
  vec3 safe = mix(dir, vec3(1e-6), lessThan(abs(dir), vec3(1e-6)));
  vec3 to_side = (sign(safe) * OE_probe_box[which].xyz - from_middle) / safe;
  float along = max(min(to_side.x, min(to_side.y, to_side.z)), 0.0);
  return world_position + dir * along - OE_probe_from[which].xyz;
}

/// what a probe saw as a surface of a roughness mirrors it along a direction from a place
vec3 oe_probe_mirrored(int which, vec3 world_position, vec3 dir, float rough) {
  float most = float(max(textureQueryLevels(OE_probe_cubes) - 1, 1));
  vec3 toward = oe_probe_direction(which, world_position, dir);
  return textureLod(OE_probe_cubes, vec4(toward, OE_probe_box[which].w), rough * most).rgb * OE_probe_from[which].w;
}

/// a probe's light from all round on a matt surface that faces n
vec3 oe_probe_round(int which, vec3 n) {
  return texture(OE_probe_round_cubes, vec4(n, OE_probe_box[which].w)).rgb * OE_probe_from[which].w;
}

/// the scene's grid of probes, where it is made (OE_grid_counts.w above a half): a box cut
/// into cells with a probe in the middle of each, and each probe's light from all round
/// in a cube of its own (probe-light.comp makes them). the box's least corner and how far
/// inside its side the light gives way to the sky's; how far across it is and its
/// strength; its cells each way. a cell's cube is x + cells.x * (y + cells.y * z)
uniform samplerCubeArray OE_grid_cubes;
uniform vec4 OE_grid_corner;
uniform vec4 OE_grid_size;
uniform vec4 OE_grid_counts;

/// how much of the grid's light a place takes: none outside its box, all of it further
/// in than the fade
float oe_grid_at(vec3 world_position) {
  if (OE_grid_counts.w < 0.5) {
    return 0.0;
  }
  vec3 inside = min(world_position - OE_grid_corner.xyz, OE_grid_corner.xyz + OE_grid_size.xyz - world_position);
  return clamp(min(inside.x, min(inside.y, inside.z)) / max(OE_grid_corner.w, 1e-4), 0.0, 1.0);
}

/// the grid's light from all round on a matt surface at a place that faces n: the eight
/// probes about the place, each by how near it is. one that stands behind the surface
/// counts for less: its light may be from the far side of the wall the place is on.
/// along_mirror is the same light about the way the surface mirrors, and how much of
/// what comes from about that way is open sky
vec3 oe_grid_round(vec3 world_position, vec3 n, vec3 mirrored_way, out vec4 along_mirror) {
  vec3 cells = OE_grid_counts.xyz;
  vec3 cell = OE_grid_size.xyz / cells;
  /// in cells from the first probe, which stands half a cell in from the corner
  vec3 at = clamp((world_position - OE_grid_corner.xyz) / cell - 0.5, vec3(0.0), cells - 1.0);
  vec3 low = floor(at);
  vec3 part = at - low;
  vec3 sum = vec3(0.0);
  vec4 mirror_sum = vec4(0.0);
  float weights = 0.0;
  for (int corner = 0; corner < 8; ++corner) {
    vec3 which = vec3(float(corner & 1), float((corner >> 1) & 1), float((corner >> 2) & 1));
    vec3 probe = min(low + which, cells - 1.0);
    vec3 nearness = mix(1.0 - part, part, which);
    vec3 probe_place = OE_grid_corner.xyz + (probe + 0.5) * cell;
    vec3 to_probe = probe_place - world_position;
    float facing = dot(to_probe, n) / max(length(to_probe), 1e-4) * 0.5 + 0.5;
    float weight = nearness.x * nearness.y * nearness.z * (facing * facing + 0.05);
    float cube = probe.x + cells.x * (probe.y + cells.y * probe.z);
    sum += texture(OE_grid_cubes, vec4(n, cube)).rgb * weight;
    mirror_sum += texture(OE_grid_cubes, vec4(mirrored_way, cube)) * weight;
    weights += weight;
  }
  along_mirror = mirror_sum / max(weights, 1e-5);
  return sum / max(weights, 1e-5) * OE_grid_size.w;
}

vec3 oe_environment_ambient(vec3 world_pos, vec3 N) {
  vec3  amb_up = texture(OE_env_cubemap, oe_world_to_volume(world_pos)).rgb;
  return oe_environment_ambient_color(amb_up, N);
}

/// the sun's shadow map is up to four maps in one texture, each over a slice of what the
/// camera sees: where a place is in each (x and y in the texture, z its depth there), and
/// how far along the camera's forward each shades to. kMostCascades and kCascadeBlend
/// (renderer/shadow_cascades.hpp)
const int OE_MOST_CASCADES = 4;
const float OE_CASCADE_BLEND = 0.1;
uniform int OE_cascade_count;
uniform vec4 OE_cascade_reach;
uniform mat4 OE_cascade_to_map[OE_MOST_CASCADES];

/// how much of the sun one cascade says a place is hidden from, 0 to 1
float oe_cascade_shadow(int cascade, vec3 world_position, vec3 normal, float facing) {
  mat4 to_map = OE_cascade_to_map[cascade];
  /// one cascade has the whole texture, more a quarter of it each
  vec4 cell = OE_cascade_count <= 1 ? vec4(0.0, 0.0, 1.0, 1.0) : vec4(float(cascade % 2) * 0.5, float(cascade / 2) * 0.5, 0.5, 0.5);

  /// the place is looked up a little off its own surface, by about a texel of the map
  /// and more the more the surface slants from the sun: a surface must not shade itself.
  /// how wide a texel is in the world is read off the matrix, whose first row is of
  /// length one over the width of the world the texture would cover
  vec2 texel = 1.0 / vec2(textureSize(OE_shadow_map, 0));
  float world_per_texel = texel.x / length(vec3(to_map[0][0], to_map[1][0], to_map[2][0]));
  vec3 lifted = world_position + normal * world_per_texel * (1.0 + 2.0 * (1.0 - facing));
  vec3 at = (to_map * vec4(lifted, 1.0)).xyz;

  /// off the cascade's part of the map there is nothing to say a place is shaded
  vec2 low = cell.xy;
  vec2 high = cell.xy + cell.zw;
  if (at.z > 1.0 || any(lessThan(at.xy, low)) || any(greaterThan(at.xy, high))) {
    return 0.0;
  }

  /// a little over a texel of depth, whatever the cascade's size, and no texel read from
  /// the cascade beside it
  float bias = 1.25 * world_per_texel * length(vec3(to_map[0][2], to_map[1][2], to_map[2][2]));
  low += texel * 0.5;
  high -= texel * 0.5;
  float shadow = 0.0;
  for (int x = -2; x <= 2; ++x) {
    for (int y = -2; y <= 2; ++y) {
      float pcf_depth = texture(OE_shadow_map, clamp(at.xy + vec2(x, y) * texel, low, high)).r;
      shadow += at.z - bias > pcf_depth ? 1.0 : 0.0;
    }
  }
  return shadow / 25.0;
}

/// how much of the sun a place is hidden from, 0 to 1
float calculate_direction_light_shadow(vec3 world_position, vec3 world_normal) {
  int count = min(OE_cascade_count, OE_MOST_CASCADES);
  if (count <= 0) {
    return 0.0;
  }
  vec3 normal = normalize(world_normal);
  float facing = clamp(dot(normal, normalize(OE_sun_dir)), 0.0, 1.0);

  /// the nearest cascade that reaches the place, by how far along the camera's forward it
  /// is. counted and not looped: a loop that reads the reaches by a changing index went
  /// from the first cascade to the last on a driver here
  float away = -(view_matrix * vec4(world_position, 1.0)).z;
  vec4 reaches = OE_cascade_reach;
  int cascade = min(int(away > reaches.x) + int(away > reaches.y) + int(away > reaches.z), count - 1);
  float shadow = oe_cascade_shadow(cascade, world_position, normal, facing);

  /// the last part of a cascade's reach goes over into the next, so that no line shows
  /// where the texels change size; the last cascade's goes over into no shadow
  float reach = cascade == 0 ? reaches.x : cascade == 1 ? reaches.y : cascade == 2 ? reaches.z : reaches.w;
  float into_next = clamp((away - reach * (1.0 - OE_CASCADE_BLEND)) / (reach * OE_CASCADE_BLEND), 0.0, 1.0);
  if (into_next > 0.0) {
    float next = cascade + 1 < count ? oe_cascade_shadow(cascade + 1, world_position, normal, facing) : 0.0;
    shadow = mix(shadow, next, into_next);
  }
  return shadow;
}

/// the lamps' shadow maps, each lamp's in its own part of the one texture, which is cut
/// into a grid of whole texels. the same numbers are in renderer/light_shadows.hpp
const int OE_MOST_SHADOWED_LIGHTS = 16;
const float OE_LIGHT_SHADOW_NEAR = 0.05;
const float OE_LIGHT_SHADOW_MARGIN = 1.05;
const float OE_WIDEST_LIGHT_SHADOW = 2.7925268;
const float OE_POINT_SHADOW_WIDEN = 1.02;
uniform sampler2D OE_light_shadow_map;
uniform int OE_light_shadow_grid;
uniform mat4 OE_light_shadow_to_map[OE_MOST_SHADOWED_LIGHTS];

/// how much of a spot light a place is hidden from, 0 to 1. map: which of the maps is the
/// light's; to_light: a unit; along: how far the place is from the light, the way it shines
float oe_spot_light_shadow(int map, vec3 world_position, vec3 normal, vec3 to_light, float along, float cone_edge) {
  ivec2 size = textureSize(OE_light_shadow_map, 0);
  int grid = max(OE_light_shadow_grid, 1);
  ivec2 part = size / grid;
  vec2 texel = 1.0 / vec2(size);
  vec2 low = vec2(ivec2(map % grid, map / grid) * part) * texel;
  vec2 high = low + vec2(part) * texel;

  /// a texel of the map is wider the farther from the lamp it falls. the place is looked up
  /// that much off its surface and that much nearer the lamp, and more the more the
  /// surface slants from it: a surface must not shade itself
  float half_width = min(acos(clamp(cone_edge, -1.0, 1.0)) * OE_LIGHT_SHADOW_MARGIN, OE_WIDEST_LIGHT_SHADOW * 0.5);
  float world_per_texel = 2.0 * tan(half_width) * max(along, 0.0) / float(part.x);
  float facing = clamp(dot(normal, to_light), 0.0, 1.0);
  vec3 lifted = world_position + normal * world_per_texel * (1.0 + 2.0 * (1.0 - facing)) + to_light * world_per_texel * 1.5;

  vec4 placed = OE_light_shadow_to_map[map] * vec4(lifted, 1.0);
  if (placed.w <= 0.0) {
    return 0.0;
  }
  /// outside the map there is nothing to say a place is shaded
  vec3 at = placed.xyz / placed.w;
  if (at.z > 1.0 || any(lessThan(at.xy, low)) || any(greaterThan(at.xy, high))) {
    return 0.0;
  }

  /// a texel of the next lamp's map is never read
  low += texel * 0.5;
  high -= texel * 0.5;
  float shadow = 0.0;
  for (int x = -1; x <= 1; ++x) {
    for (int y = -1; y <= 1; ++y) {
      float nearest = texture(OE_light_shadow_map, clamp(at.xy + vec2(x, y) * texel, low, high)).r;
      shadow += at.z > nearest ? 1.0 : 0.0;
    }
  }
  return shadow / 9.0;
}

/// how much of a point light a place is hidden from, 0 to 1. the light has six maps in its
/// part of the texture, three across and two down, one each way along each axis: +x, -x,
/// +y, -y, +z, -z. point_light_space in renderer/light_shadows.cpp draws them, and this
/// finds a place in them from where the light is alone, so the two change together
float oe_point_light_shadow(int map, vec3 world_position, vec3 normal, vec3 to_light, vec3 light_position, float range) {
  ivec2 size = textureSize(OE_light_shadow_map, 0);
  int grid = max(OE_light_shadow_grid, 1);
  ivec2 part = size / grid;
  ivec2 face_size = ivec2(part.x / 3, part.y / 2);

  /// moved off its surface and towards the lamp by a texel where it is, as a spot light's
  vec3 from = world_position - light_position;
  vec3 wide = abs(from);
  float world_per_texel = 2.0 * OE_POINT_SHADOW_WIDEN * max(wide.x, max(wide.y, wide.z)) / float(face_size.x);
  float facing = clamp(dot(normal, to_light), 0.0, 1.0);
  from += normal * world_per_texel * (1.0 + 2.0 * (1.0 - facing)) + to_light * world_per_texel * 1.5;

  /// its map is the one along the axis it is farthest along. seen: where it is across
  /// that map, right and up as the map was drawn, and how far along
  wide = abs(from);
  int face = 0;
  vec3 seen = vec3(0.0);
  if (wide.x >= wide.y && wide.x >= wide.z) {
    face = from.x > 0.0 ? 0 : 1;
    seen = vec3(from.x > 0.0 ? from.z : -from.z, from.y, wide.x);
  } else if (wide.y >= wide.z) {
    face = from.y > 0.0 ? 2 : 3;
    seen = vec3(from.y > 0.0 ? from.x : -from.x, from.z, wide.y);
  } else {
    face = from.z > 0.0 ? 4 : 5;
    seen = vec3(from.z > 0.0 ? -from.x : from.x, from.y, wide.z);
  }
  float begins = OE_LIGHT_SHADOW_NEAR;
  float ends = max(range, begins * 2.0);
  if (seen.z <= begins) {
    return 0.0;
  }
  /// the depth the map holds of a place this far along
  float depth = 0.5 + 0.5 * ((ends + begins) / (ends - begins) - 2.0 * ends * begins / ((ends - begins) * seen.z));
  if (depth > 1.0) {
    return 0.0;
  }

  vec2 texel = 1.0 / vec2(size);
  vec2 low = vec2(ivec2(map % grid, map / grid) * part + ivec2(face % 3, face / 3) * face_size) * texel;
  vec2 high = low + vec2(face_size) * texel;
  vec2 at = low + (seen.xy / (seen.z * OE_POINT_SHADOW_WIDEN) * 0.5 + 0.5) * (high - low);

  /// a texel of the next map is never read
  low += texel * 0.5;
  high -= texel * 0.5;
  float shadow = 0.0;
  for (int x = -1; x <= 1; ++x) {
    for (int y = -1; y <= 1; ++y) {
      float nearest = texture(OE_light_shadow_map, clamp(at + vec2(x, y) * texel, low, high)).r;
      shadow += depth > nearest ? 1.0 : 0.0;
    }
  }
  return shadow / 9.0;
}

const float OE_PI = 3.14159265359;

/// the three parts of the usual highlight off a rough surface (GGX), with a the roughness
/// squared: how many of the surface's facets face halfway between light and eye, how many
/// of those are not hidden by their neighbours, and how much a facet mirrors at that angle
float oe_ggx_distribution(float n_h, float a) {
  float a2 = a * a;
  float d = n_h * n_h * (a2 - 1.0) + 1.0;
  return a2 / (OE_PI * d * d);
}

float oe_ggx_visibility(float n_l, float n_v, float a) {
  return 0.5 / max(mix(2.0 * n_l * n_v, n_l + n_v, a), 1e-4);
}

vec3 oe_fresnel(vec3 f0, float cosine) {
  return f0 + (1.0 - f0) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
}

/// what a surface sends to the eye of the light one light gives it. a light's colour is
/// what a white matt surface facing it shows, so the body takes it whole and the highlight
/// is scaled to keep its share
vec3 oe_light_response(vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 body, vec3 f0, float a) {
  float n_l = dot(n, l);
  if (n_l <= 0.0) {
    return vec3(0.0);
  }
  vec3 h = normalize(l + v);
  float n_v = max(dot(n, v), 1e-3);
  vec3 highlight = oe_ggx_distribution(max(dot(n, h), 0.0), a) * oe_ggx_visibility(n_l, n_v, a) * oe_fresnel(f0, max(dot(v, h), 0.0));
  return (body + highlight * OE_PI) * radiance * n_l;
}

#ifdef OE_SURFACE_LIGHT
  /// the point and the surface being lit, for the surface's own light function: set by
  /// oe_lit_surface before the lights are gone through
  oe_point OE_lit_at;
  oe_surface OE_lit_surface;

  vec3 oe_light_default(in oe_surface s, in oe_light l) {
    float rough = clamp(s.roughness, 0.08, 1.0);
    return oe_light_response(s.normal, l.eye, l.direction, l.color * l.reach, s.color * (1.0 - s.metalness), mix(vec3(0.04), s.color, s.metalness), rough * rough);
  }
#endif

/// what a surface sends to the eye of one light: by its material's own light function
/// where the shader was built with one (asked of a light behind the surface too), else
/// the engine's. reach is how much of the light the shadows let through
vec3 oe_light_sent(vec3 n, vec3 v, vec3 l, vec3 color, float reach, bool sun, vec3 body, vec3 f0, float a) {
#ifdef OE_SURFACE_LIGHT
  return light(OE_lit_at, OE_lit_surface, oe_light(l, v, color, reach, sun));
#else
  return oe_light_response(n, v, l, color * reach, body, f0, a);
#endif
}

/// which lights reach each part of the view (renderer/light_lists.hpp): two numbers a
/// cell, where its lights begin in here and how many they are, then every cell's lights
layout (std430) readonly buffer light_lists_buffer {
  uint light_lists[];
};
/// how many cells across, down and deep (none across: the view has no lists), how deep a
/// cell a depth is in, and world to the clip space of the view the lists were made for
uniform vec4 OE_light_grid;
uniform vec2 OE_light_grid_depth;
uniform mat4 OE_light_grid_view;

/// what one of the frame's lights sends to the eye off a place. body, f0 and a are the
/// surface's, as calculate_lighting works them out
vec3 oe_light_at(int i, vec3 world_position, vec3 n, vec3 v, vec3 body, vec3 f0, float a, float shadows) {
  if (lights[i].type == 2.f) {
    /// directional (gpu::light::kDirection): direction.xyz points TOWARD the light, with
    /// no falling off and no shadow
    return oe_light_sent(n, v, normalize(lights[i].direction.xyz), lights[i].color.rgb, 1.0, false, body, f0, a);
  }
  /// a point or a spot light: nothing of it past its range, and a light of no kind has none
  vec3 to_light = lights[i].position.xyz - world_position;
  float dist = length(to_light);
  if (dist >= lights[i].range) {
    return vec3(0.0);
  }
  vec3 l = to_light / max(dist, 1e-4);
  float arrives = oe_light_falloff(dist, lights[i].range);
  float reach = 1.0;
  /// the nearest few lamps to the camera have a shadow map
  int map = int(lights[i].direction.w) - 1;
  if (lights[i].type == 3.f) {
    vec3 shines = normalize(lights[i].direction.xyz);
    arrives *= oe_spot_cone(shines, -l, lights[i].cone_edge, lights[i].cone_scale);
    if (map >= 0 && shadows > 0.0 && arrives > 0.0) {
      reach = 1.0 - oe_spot_light_shadow(map, world_position, n, l, dist * dot(-l, shines), lights[i].cone_edge);
    }
  } else if (lights[i].type == 1.f && map >= 0 && shadows > 0.0) {
    reach = 1.0 - oe_point_light_shadow(map, world_position, n, l, lights[i].position.xyz, lights[i].range);
  }
  return oe_light_sent(n, v, l, lights[i].color.rgb * arrives, reach, false, body, f0, a);
}

/// rgb is the light a surface sends to the eye; a is how much of that is mirrored sky,
/// which a see-through surface shows however thin it is. occlusion is how much of the light
/// from all round reaches the place, by its material: a light's own beam is not dimmed by it.
/// shadows is 0 for a thing no shadow falls on, 1 for any other. sky_mirror is the part
/// of rgb that is the sky's mirror image, for a pass that puts what the screen mirrors in
/// its place
vec4 calculate_lighting(vec3 diffuse, vec3 world_position, vec3 world_normal, float roughness, float metalness, float occlusion, float shadows, out vec3 sky_mirror) {
  vec3 n = normalize(world_normal);
  vec3 v = oe_to_eye(world_position);

  /// roughness is roughness: 0 a mirror, 1 chalk. a metal has no colour of its own under
  /// its shine and mirrors in its colour; anything else mirrors a little of everything
  float rough = clamp(roughness, 0.08, 1.0);
  float a = rough * rough;
  vec3 body = diffuse * (1.0 - metalness);
  vec3 f0 = mix(vec3(0.04), diffuse, metalness);

  /// the lights that reach this part of the view, where the view has lists of them, and
  /// every light where it has none: a loop each, so neither asks which it is at every
  /// light. the cell is found by the same sums in light_list_tests
  vec3 direct = vec3(0.0);
  if (OE_light_grid.x > 0.0) {
    ivec3 cells = ivec3(OE_light_grid.xyz);
    vec4 clip = OE_light_grid_view * vec4(world_position, 1.0);
    float depth = max(clip.w, 1e-6);
    ivec2 across = clamp(ivec2((clip.xy / depth * 0.5 + 0.5) * vec2(cells.xy)), ivec2(0), cells.xy - 1);
    int deep = clamp(int(floor(log(depth) * OE_light_grid_depth.x + OE_light_grid_depth.y)), 0, cells.z - 1);
    int cell = ((deep * cells.y + across.y) * cells.x + across.x) * 2;
    int first = int(light_lists[cell]);
    int count = int(light_lists[cell + 1]);
    for (int k = 0; k < count; ++k) {
      direct += oe_light_at(int(light_lists[first + k]), world_position, n, v, body, f0, a, shadows);
    }
  } else {
    for (int i = 0; i < OE_num_lights; ++i) {
      direct += oe_light_at(i, world_position, n, v, body, f0, a, shadows);
    }
  }

  /// the sun is the environment's, and the one light with a shadow map
  float in_sun = shadows > 0.0 ? 1.0 - calculate_direction_light_shadow(world_position, n) : 1.0;
  direct += oe_light_sent(n, v, normalize(sun_direction.xyz), sun_color.rgb * sun_color.w, in_sun, true, body, f0, a);

  /// the sky lights what the sun does not reach: its light from all round on the body,
  /// dimmed by what stands over the place, and its mirror image in the shine, smeared by
  /// the roughness. a place shaded from the sun still has the sky
  /// read one of the volume's cells out from the surface: read at the surface a thing
  /// took the shade of its own cells, which showed on it as blocks
  vec3 cell = world_extent() / vec3(textureSize(OE_env_cubemap, 0));
  vec4 env = texture(OE_env_cubemap, oe_world_to_volume(world_position + n * max(cell.x, max(cell.y, cell.z))));
  vec3 sky_light;
  /// the sky's mirror image with nothing standing over the place
  vec3 sky_mirror_open;
  if (OE_sky_light_made > 0.5) {
    sky_light = texture(OE_sky_round_cube, oe_sky_turned(n)).rgb * oe_sky_strength() * world_max.w * env.a;
    sky_mirror_open = oe_sky_mirrored(reflect(-v, n), rough) * world_max.w;
  } else {
    /// a pipeline that does not make the sky's light: the sky's three colours summed
    sky_light = oe_environment_ambient_color(env.rgb, n) * env.a;
    sky_mirror_open = oe_sky_color(reflect(-v, n), rough) * world_max.w;
  }
  /// the fog between the place and the sky is in the sky's mirror image, as it is over the
  /// sky itself: a floor does not mirror a sun the fog hides
  sky_mirror_open = oe_fogged(sky_mirror_open, oe_fog_sky_cover(world_position, reflect(-v, n)));
  vec3 mirrored = sky_mirror_open * mix(1.0, env.a, 0.5);
  /// inside the grid's box, the light from all round of the probes about the place in the
  /// sky's stead. the grid has no mirror image: the sky's stays for as much of the sky as
  /// the probes see about the mirrored way, beside what an open place sees that way (all
  /// of it upward, half at the horizon), and the rest is the grid's light from about that
  /// way. under a roof that is the room, blurred; out of its open side, the sky
  float in_grid = oe_grid_at(world_position);
  if (in_grid > 0.0) {
    vec3 mirrored_way = reflect(-v, n);
    vec4 grid_along;
    vec3 grid_light = oe_grid_round(world_position, n, mirrored_way, grid_along);
    float open_sky = clamp(grid_along.a / max(0.5 + 0.5 * mirrored_way.y, 0.25), 0.0, 1.0);
    sky_light = mix(sky_light, grid_light, in_grid);
    mirrored = mix(mirrored, mix(grid_along.rgb * OE_grid_size.w, sky_mirror_open, open_sky), in_grid);
  }
  /// inside a reflection probe's box, what the probe saw in the sky's stead. it has what
  /// stands over the place in it already, so the volume's shade is not taken from it
  int probe = 0;
  float in_probe = oe_probe_at(world_position, probe);
  if (in_probe > 0.0) {
    sky_light = mix(sky_light, oe_probe_round(probe, n), in_probe);
    mirrored = mix(mirrored, oe_probe_mirrored(probe, world_position, reflect(-v, n), rough), in_probe);
  }
  vec3 mirror = f0 + (max(vec3(1.0 - rough), f0) - f0) * pow(1.0 - max(dot(n, v), 0.0), 5.0);

  sky_mirror = mirror * mirrored * occlusion;
  return vec4(direct + body * sky_light * occlusion + sky_mirror, (mirror.r + mirror.g + mirror.b) / 3.0);
}

vec4 calculate_lighting(vec3 diffuse, vec3 world_position, vec3 world_normal, float roughness, float metalness, float occlusion, float shadows) {
  vec3 sky_mirror;
  return calculate_lighting(diffuse, world_position, world_normal, roughness, metalness, occlusion, shadows, sky_mirror);
}

vec4 calculate_lighting(vec3 diffuse, vec3 world_position, vec3 world_normal, float roughness, float metalness, float occlusion) {
  return calculate_lighting(diffuse, world_position, world_normal, roughness, metalness, occlusion, 1.0);
}

vec4 calculate_lighting(vec3 diffuse, vec3 world_position, vec3 world_normal, float roughness, float metalness) {
  return calculate_lighting(diffuse, world_position, world_normal, roughness, metalness, 1.0);
}
