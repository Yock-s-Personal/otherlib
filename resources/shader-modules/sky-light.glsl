/// the sums the sky's light is made by (sky-light.comp): the sky as a surface of a
/// roughness mirrors it, and the light from all round. a reflection probe's light is made
/// by the same sums of what the probe saw (probe-light.comp), which says
/// OE_SKY_SOURCE_GIVEN and has an oe_sky_source of its own

const float OE_PI = 3.14159265359;
/// how many directions of the sky go into each texel
const uint OE_SKY_SAMPLES = 64u;

/// the sky along a direction, neither turned nor dimmed: those are applied where the
/// light is read. the sun's disk of a sky of three colours is not in it, the sun lights
/// by itself. part is how much of the sky the direction stands for: a picture is read as
/// coarse as that is wide (read fine, a small bright sun would be in some texels and not
/// in others), and the line between sky and ground is smeared by it, which read sharp
/// left rings in what a rough ball mirrors
#ifdef OE_SKY_SOURCE_GIVEN
vec3 oe_sky_source(vec3 dir, float part);
#else
vec3 oe_sky_source(vec3 dir, float part) {
  if (OE_sky_picture.x > 0.5) {
    ivec2 picture = textureSize(OE_sky_map, 0);
    float texel_part = 4.0 * OE_PI / float(max(picture.x * picture.y, 1));
    return oe_sky_picture_at(oe_sky_place(dir, 0.0), max(0.5 * log2(part / texel_part) + 1.0, 0.0));
  }
  return oe_sky_color(dir, min(sqrt(part / OE_PI), 0.15));
}
#endif

/// points spread evenly over a square, the same ones for every texel
vec2 oe_spread(uint i, uint count) {
  uint bits = (i << 16u) | (i >> 16u);
  bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
  bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
  bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
  bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
  return vec2((float(i) + 0.5) / float(count), float(bits) * 2.3283064365386963e-10);
}

/// two directions across a third
void oe_sides(vec3 n, out vec3 side, out vec3 other_side) {
  side = normalize(abs(n.y) < 0.999 ? cross(vec3(0.0, 1.0, 0.0), n) : vec3(1.0, 0.0, 0.0));
  other_side = cross(n, side);
}

/// the light from all round on a matt surface that faces n: more directions near the way
/// it faces, by how much each lights it
vec3 oe_sky_round(vec3 n) {
  vec3 side;
  vec3 other_side;
  oe_sides(n, side, other_side);
  vec3 sum = vec3(0.0);
  for (uint i = 0u; i < OE_SKY_SAMPLES; ++i) {
    vec2 xi = oe_spread(i, OE_SKY_SAMPLES);
    float r = sqrt(xi.x);
    float facing = sqrt(max(1.0 - xi.x, 0.0));
    vec3 l = side * (r * cos(2.0 * OE_PI * xi.y)) + other_side * (r * sin(2.0 * OE_PI * xi.y)) + n * facing;
    float chance = max(facing, 1e-3) / OE_PI;
    sum += oe_sky_source(l, 1.0 / (float(OE_SKY_SAMPLES) * chance));
  }
  return sum / float(OE_SKY_SAMPLES);
}

/// the sky as a surface of a roughness mirrors it along n, looked at straight on: the
/// directions its shine is made of, each by how much it gives
vec3 oe_sky_blurred(vec3 n, float rough) {
  vec3 side;
  vec3 other_side;
  oe_sides(n, side, other_side);
  float a = rough * rough;
  float a2 = a * a;
  vec3 sum = vec3(0.0);
  float weight = 0.0;
  for (uint i = 0u; i < OE_SKY_SAMPLES; ++i) {
    vec2 xi = oe_spread(i, OE_SKY_SAMPLES);
    float cos_h = sqrt((1.0 - xi.x) / (1.0 + (a2 - 1.0) * xi.x));
    float sin_h = sqrt(max(1.0 - cos_h * cos_h, 0.0));
    vec3 h = side * (sin_h * cos(2.0 * OE_PI * xi.y)) + other_side * (sin_h * sin(2.0 * OE_PI * xi.y)) + n * cos_h;
    vec3 l = 2.0 * dot(n, h) * h - n;
    float facing = dot(n, l);
    if (facing <= 0.0) {
      continue;
    }
    float under = cos_h * cos_h * (a2 - 1.0) + 1.0;
    float chance = max(a2 / (OE_PI * under * under) * 0.25, 1e-4);
    sum += oe_sky_source(l, 1.0 / (float(OE_SKY_SAMPLES) * chance)) * facing;
    weight += facing;
  }
  return sum / max(weight, 1e-4);
}
