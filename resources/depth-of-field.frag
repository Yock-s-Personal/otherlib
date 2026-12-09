#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"

/// a camera's depth of field: the lit picture with what is nearer or farther than the
/// camera is focused spread as a lens spreads it, made at half the picture's size each
/// way, which is a quarter of the work: what is spread has no detail to lose. beside
/// each colour is how many pixels it is spread, and the tone pass and the bloom take
/// this over the lit picture by that (shader-modules/focus.glsl), so that what is sharp
/// stays the lit picture's own. run only for a camera with a defocus angle

in vec2 frag_tex_coords;
out vec4 frag_color;

/// the lit picture, before the tone curve
uniform sampler2D OE_lit;
/// the depth the geometry pass kept
uniform sampler2D OE_depth;
/// how far before the camera a thing is sharp; how far to each side a thing endlessly far
/// is spread, and the most anything is, both as a share of the picture's height
uniform vec4 OE_post_focus;

/// places read about each pixel, spread evenly over a disc of the most spread
const int OE_FOCUS_TAPS = 48;
/// the turn from one place to the next that never lines them up
const float OE_FOCUS_TURN = 2.39996323;

/// the geometry pass's sixth target, whose fourth number says something was drawn at a
/// pixel
uniform sampler2D OE_drawn;

float oe_far_off(ivec2 pixel) {
  /// the sky has no depth of its own: its pixels hold what the target was cleared to,
  /// which read as a depth is a hand from the lens. it is as far as anything can be
  if (texelFetch(OE_drawn, pixel, 0).a < 1.5) {
    return 1.0e6;
  }
  return -oe_view_depth(texelFetch(OE_depth, pixel, 0).r);
}

/// how many pixels to each side a thing so far before the camera is spread
float oe_spread(float far_off, float height) {
  float off = max(far_off, 1e-3);
  return min(abs(off - OE_post_focus.x) / off * OE_post_focus.y, OE_post_focus.z) * height;
}

void main() {
  /// the lit picture's size, which the spread is counted in: this one's is half of it
  ivec2 size = textureSize(OE_lit, 0);
  ivec2 pixel = clamp(ivec2(frag_tex_coords * vec2(size)), ivec2(0), size - 1);
  float height = float(size.y);
  float far_here = oe_far_off(pixel);
  float spread_here = oe_spread(far_here, height);
  float most = OE_post_focus.z * height;

  /// a colour is read from the one pixel its depth is of, here and below, and not
  /// smoothed from those about it: at a sharp thing's edge the smoothed colour has the
  /// thing's shine in it under the depth of what is behind, and that was spread as specks
  vec3 sum = max(texelFetch(OE_lit, pixel, 0).rgb, vec3(0.0));
  float count = 1.0;
  float spread = spread_here;
  for (int tap = 0; tap < OE_FOCUS_TAPS; ++tap) {
    float out_by = most * sqrt((float(tap) + 0.5) / float(OE_FOCUS_TAPS));
    float turn = float(tap) * OE_FOCUS_TURN;
    vec2 at = frag_tex_coords + vec2(cos(turn), sin(turn)) * out_by / vec2(size);
    ivec2 there = clamp(ivec2(at * vec2(size)), ivec2(0), size - 1);
    float far_there = oe_far_off(there);
    float spread_there = oe_spread(far_there, height);
    /// what is behind this pixel is spread over it no further than this pixel is spread
    /// itself: a sharp thing keeps its edge against what is out of focus behind it, and
    /// what is out of focus in front spreads over what is behind
    if (far_there > far_here) {
      spread_there = min(spread_there, spread_here * 2.0);
    }
    /// a place counts where its own spread reaches this pixel; one that does not counts
    /// as the mean so far, so that the picture is as bright as it was
    float reaches = smoothstep(out_by - 0.5, out_by + 0.5, spread_there);
    vec3 seen = max(texelFetch(OE_lit, there, 0).rgb, vec3(0.0));
    /// a number that is none would be spread over the whole disc
    if (any(isnan(seen)) || any(isinf(seen))) {
      seen = vec3(0.0);
    }
    sum += mix(sum / count, seen, reaches);
    count += 1.0;
    /// a sharp place that something out of focus spreads over is as spread as that is
    spread = max(spread, spread_there * reaches);
  }
  frag_color = vec4(sum / count, spread);
}
