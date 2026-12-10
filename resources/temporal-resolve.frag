#include "shader-modules/camera.glsl"
#include "shader-modules/motion.glsl"

/// the temporal anti-aliasing: the finished picture of this frame, drawn shifted by a
/// part of a pixel, mixed into the picture kept of the frames before. over a round of
/// shifts each pixel has been drawn at many places within itself, which is what smooths
/// its edges. run only in the one view that has the kept picture

in vec2 frag_tex_coords;
out vec4 frag_color;

/// this frame's picture after the tone curve, the picture kept of the frames before, how
/// far each pixel moved and how far off it is (the geometry pass's targets)
uniform sampler2D OE_color;
uniform sampler2D OE_kept;
uniform sampler2D OE_moved;
uniform sampler2D OE_depth;

/// the kept picture between its pixels, by a curve through four of them each way in five
/// reads: read flat between two, it is softened a little more every frame it moves
vec3 oe_kept_at(vec2 at) {
  vec2 size = vec2(textureSize(OE_kept, 0));
  vec2 place = at * size;
  vec2 middle = floor(place - 0.5) + 0.5;
  vec2 part = place - middle;
  vec2 first = part * (-0.5 + part * (1.0 - 0.5 * part));
  vec2 second = 1.0 + part * part * (-2.5 + 1.5 * part);
  vec2 third = part * (0.5 + part * (2.0 - 1.5 * part));
  vec2 fourth = part * part * (-0.5 + 0.5 * part);
  vec2 both = second + third;
  vec2 before = (middle - 1.0) / size;
  vec2 between = (middle + third / both) / size;
  vec2 after = (middle + 2.0) / size;
  /// the four corners weigh next to nothing and are left out
  vec4 sum = vec4(textureLod(OE_kept, vec2(between.x, before.y), 0.0).rgb, 1.0) * (both.x * first.y);
  sum += vec4(textureLod(OE_kept, vec2(before.x, between.y), 0.0).rgb, 1.0) * (first.x * both.y);
  sum += vec4(textureLod(OE_kept, between, 0.0).rgb, 1.0) * (both.x * both.y);
  sum += vec4(textureLod(OE_kept, vec2(after.x, between.y), 0.0).rgb, 1.0) * (fourth.x * both.y);
  sum += vec4(textureLod(OE_kept, vec2(between.x, after.y), 0.0).rgb, 1.0) * (both.x * fourth.y);
  return max(sum.rgb / sum.a, vec3(0.0));
}

void main() {
  ivec2 pixel = ivec2(gl_FragCoord.xy);
  ivec2 last = textureSize(OE_color, 0) - 1;
  vec3 now = texelFetch(OE_color, pixel, 0).rgb;
  /// nothing kept yet: the frame itself
  if (OE_post_aliasing.y <= 0.0) {
    frag_color = vec4(now, 1.0);
    return;
  }

  /// what the nine pixels about hold this frame, and how the nearest thing among them
  /// moved: an edge moves with what is in front, on both sides of it
  vec3 least = now;
  vec3 most = now;
  vec2 moved = vec2(0.0);
  float nearest = 2.0;
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      ivec2 at = clamp(pixel + ivec2(x, y), ivec2(0), last);
      vec3 about = texelFetch(OE_color, at, 0).rgb;
      least = min(least, about);
      most = max(most, about);
      vec4 kept = texelFetch(OE_moved, at, 0);
      float far_off = texelFetch(OE_depth, at, 0).r;
      if (oe_drawn(kept) && far_off < nearest) {
        nearest = far_off;
        moved = kept.rg;
      }
    }
  }
  /// nothing but sky about: it turns with the camera
  if (nearest > 1.5) {
    moved = oe_sky_moved(frag_tex_coords);
  }

  vec2 was_at = frag_tex_coords - moved;
  if (any(lessThan(was_at, vec2(0.0))) || any(greaterThan(was_at, vec2(1.0)))) {
    frag_color = vec4(now, 1.0);
    return;
  }
  /// what was kept is held to what is about this frame: what was behind a thing that
  /// has moved away is not left trailing it
  vec3 was = clamp(oe_kept_at(was_at), least, most);
  frag_color = vec4(mix(now, was, OE_post_aliasing.y), 1.0);
}
