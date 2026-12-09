#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"
#include "shader-modules/focus.glsl"
#include "shader-modules/motion.glsl"

/// motion blur: the lit picture with what moved in the frame spread along its way, the
/// camera's depth of field already in it. the bloom and the tone pass take it in place
/// of the lit picture. a moving thing is spread past its own edge over what stands still
/// behind it, and what stands still in front of a moving thing keeps its edge. run only
/// in a view with motion blur

in vec2 frag_tex_coords;
out vec4 frag_color;

/// the lit picture, before the tone curve, and what the depth of field spreads of it
uniform sampler2D OE_lit;
uniform sampler2D OE_focused;
uniform vec4 OE_post_focus;
/// how far each pixel moved (the geometry pass's sixth target), and the fastest movement
/// in each square of 16 pixels (motion-tiles.frag), in pixels a frame
uniform sampler2D OE_moved;
uniform sampler2D OE_tiles;
/// the depth the geometry pass kept
uniform sampler2D OE_depth;
/// the share of the frame's movement that is spread; the most pixels to each side
uniform vec4 OE_post_motion;

/// places read along the way, to both sides of the pixel
const int OE_MOTION_TAPS = 16;
const int OE_MOTION_TILE = 16;
/// how many squares to each side a pixel looks for something fast: as far as the most
/// a thing is spread
const int OE_MOTION_REACH = 2;

vec3 oe_lit_at(vec2 at) {
  vec3 seen = textureLod(OE_lit, at, 0.0).rgb;
  if (OE_post_focus.y > 0.0) {
    seen = oe_focused(OE_focused, seen, at);
  }
  return max(seen, vec3(0.0));
}

/// how far before the camera a pixel is. the sky is as far as anything can be
float oe_far_off(vec4 kept, ivec2 pixel) {
  return oe_drawn(kept) ? -oe_view_depth(texelFetch(OE_depth, pixel, 0).r) : 1.0e6;
}

/// how many pixels to each side a pixel is spread by its own movement
float oe_own_spread(vec4 kept, vec2 sky_moved, vec2 size) {
  vec2 pixels = (oe_drawn(kept) ? kept.rg : sky_moved) * size;
  return min(length(pixels) * OE_post_motion.x * 0.5, OE_post_motion.y);
}

/// 1 where the first is as near as the second or nearer, down to 0 as it falls behind
float oe_no_farther(float first, float second) {
  float give = 0.05 + 0.02 * min(first, second);
  return clamp(1.0 - (first - second) / give, 0.0, 1.0);
}

/// how much of a thing spread so far to each side lies so far along
float oe_cone(float along, float spread) {
  return clamp(1.0 - along / max(spread, 1.0e-3), 0.0, 1.0);
}

float oe_within(float along, float spread) {
  return 1.0 - smoothstep(0.95 * spread, 1.05 * spread + 1.0e-3, along);
}

void main() {
  ivec2 size = textureSize(OE_lit, 0);
  ivec2 pixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), size - 1);
  vec3 here = oe_lit_at(frag_tex_coords);

  /// the fastest thing about: what may be spread over this pixel, its own or not
  ivec2 tiles = textureSize(OE_tiles, 0);
  ivec2 tile = pixel / OE_MOTION_TILE;
  vec2 fastest = vec2(0.0);
  float most = 0.0;
  for (int y = -OE_MOTION_REACH; y <= OE_MOTION_REACH; ++y) {
    for (int x = -OE_MOTION_REACH; x <= OE_MOTION_REACH; ++x) {
      vec2 moved = texelFetch(OE_tiles, clamp(tile + ivec2(x, y), ivec2(0), tiles - 1), 0).rg;
      float far = dot(moved, moved);
      if (far > most) {
        most = far;
        fastest = moved;
      }
    }
  }
  float reach = min(sqrt(most) * OE_post_motion.x * 0.5, OE_post_motion.y);
  if (reach < 0.5) {
    frag_color = vec4(here, 1.0);
    return;
  }
  vec2 way = fastest / sqrt(most);

  vec2 sky_moved = oe_sky_moved(frag_tex_coords);
  vec4 kept_here = texelFetch(OE_moved, pixel, 0);
  float far_here = oe_far_off(kept_here, pixel);
  float spread_here = oe_own_spread(kept_here, sky_moved, vec2(size));

  /// the places are shifted along the way by a number that is another at every pixel:
  /// sixteen places leave steps in a long streak, and this makes fine grain of them
  float shift = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
  float weights = 1.0 / max(spread_here, 0.5);
  vec3 sum = here * weights;
  for (int tap = 0; tap < OE_MOTION_TAPS; ++tap) {
    float along = mix(-reach, reach, (float(tap) + 0.5 + shift) / float(OE_MOTION_TAPS));
    vec2 at = frag_tex_coords + way * along / vec2(size);
    ivec2 there = clamp(ivec2(at * vec2(size)), ivec2(0), size - 1);
    vec4 kept_there = texelFetch(OE_moved, there, 0);
    float far_there = oe_far_off(kept_there, there);
    float spread_there = oe_own_spread(kept_there, sky_moved, vec2(size));
    float off = abs(along);
    /// a place in front of this pixel counts as far as its own movement reaches here; one
    /// behind it, as far as this pixel's own reaches there; and two that both reach
    float weight = oe_no_farther(far_there, far_here) * oe_cone(off, spread_there)
      + oe_no_farther(far_here, far_there) * oe_cone(off, spread_here)
      + oe_within(off, spread_there) * oe_within(off, spread_here) * 2.0;
    sum += oe_lit_at(at) * weight;
    weights += weight;
  }
  frag_color = vec4(sum / weights, 1.0);
}
