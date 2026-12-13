#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"

/// what is counted is weighed by this. with it a floor is shut in by a wall that stands
/// on it about as the sums say it is within half the distance: four tenths at a tenth of
/// the distance from the wall, a tenth at four tenths
const float OE_AO_WEIGHT = 1.6;

/// how much of the sky's light reaches each place on the screen past what is near it: 1
/// where nothing is near, less in a corner or under a thing. it looks at what is drawn
/// round the place, within a distance in the world, and counts what stands over the
/// place's surface: the more the nearer it is and the higher over the surface. only what
/// is on the screen can shut a place in

in vec2 frag_tex_coords;
out float frag_occlusion;

uniform sampler2D OE_depth;
uniform sampler2D OE_normal;
/// how far round a place is looked at, in the world's units
uniform float OE_screen_ao_radius;
/// 0 is none of it, 1 what is found, more is darker
uniform float OE_screen_ao_strength;

const int OE_AO_LOOKS = 12;
/// the looks lie along a spiral out from the place, wound this often
const float OE_AO_WINDS = 5.0;
/// no further than this on the screen, in pixels: a place right before the camera would
/// otherwise look across the whole picture
const float OE_AO_MOST_REACH = 96.0;
/// the spiral is turned by this from one pixel to the next, the same again every four
/// pixels each way: the blur after this pass is four pixels square and takes it out
const float OE_AO_TURNS[16] = float[16](
   0.0 / 16.0,  8.0 / 16.0,  2.0 / 16.0, 10.0 / 16.0,
  12.0 / 16.0,  4.0 / 16.0, 14.0 / 16.0,  6.0 / 16.0,
   3.0 / 16.0, 11.0 / 16.0,  1.0 / 16.0,  9.0 / 16.0,
  15.0 / 16.0,  7.0 / 16.0, 13.0 / 16.0,  5.0 / 16.0);

void main() {
  ivec2 size = textureSize(OE_depth, 0);
  ivec2 pixel = ivec2(gl_FragCoord.xy);
  vec3 world_normal = texelFetch(OE_normal, pixel, 0).rgb;
  /// the sky has no surface
  if (OE_screen_ao_strength <= 0.0 || dot(world_normal, world_normal) < 0.5) {
    frag_occlusion = 1.0;
    return;
  }

  vec3 n = normalize(mat3(view_matrix) * world_normal);
  vec3 place = oe_view_place((vec2(pixel) + 0.5) / vec2(size), oe_view_depth(texelFetch(OE_depth, pixel, 0).r));
  /// how many pixels the distance is at the place's depth
  float narrows = projection_matrix[2][3] * place.z + projection_matrix[3][3];
  float reach = min(OE_screen_ao_radius * projection_matrix[1][1] * 0.5 * float(size.y) / max(narrows, 1e-4), OE_AO_MOST_REACH);
  if (reach < 1.0) {
    frag_occlusion = 1.0;
    return;
  }
  /// the distance that many pixels are, where the reach was cut short
  float radius = reach * max(narrows, 1e-4) / (projection_matrix[1][1] * 0.5 * float(size.y));
  /// what stands this little over the surface is the surface itself, as exactly as its
  /// depth is kept
  float slack = 0.02 * radius + 0.001 * abs(place.z);

  float turned = OE_AO_TURNS[(pixel.y & 3) * 4 + (pixel.x & 3)] * 6.28318530718;
  float shut = 0.0;
  for (int i = 0; i < OE_AO_LOOKS; ++i) {
    float part = (float(i) + 0.5) / float(OE_AO_LOOKS);
    float about = part * OE_AO_WINDS * 6.28318530718 + turned;
    ivec2 at = pixel + ivec2(vec2(cos(about), sin(about)) * (part * reach));
    if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size))) {
      continue;
    }
    vec3 to = oe_view_place((vec2(at) + 0.5) / vec2(size), oe_view_depth(texelFetch(OE_depth, at, 0).r)) - place;
    float apart = dot(to, to);
    /// nothing from further than the distance, and less the nearer to it
    float within = max(1.0 - apart / (radius * radius), 0.0);
    shut += within * max(dot(to, n) - slack, 0.0) / (apart + 1e-4 * radius * radius);
  }
  float reaches = clamp(1.0 - OE_AO_WEIGHT * radius * shut / float(OE_AO_LOOKS), 0.0, 1.0);
  frag_occlusion = pow(reaches, OE_screen_ao_strength);
}
