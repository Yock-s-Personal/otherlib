#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"

/// the screen's occlusion smoothed over four pixels by four, which is how often the pass
/// before this turns its looks the same way again. a pixel much nearer or further than
/// the one in the middle is left out: a thing does not take the shade of what is behind it

in vec2 frag_tex_coords;
out float frag_occlusion;

uniform sampler2D OE_occlusion;
uniform sampler2D OE_depth;

void main() {
  ivec2 last = textureSize(OE_occlusion, 0) - 1;
  ivec2 pixel = ivec2(gl_FragCoord.xy);
  float here = oe_view_depth(texelFetch(OE_depth, pixel, 0).r);
  float apart = 0.02 * abs(here) + 0.05;

  float sum = texelFetch(OE_occlusion, pixel, 0).r;
  float count = 1.0;
  for (int y = -2; y < 2; ++y) {
    for (int x = -2; x < 2; ++x) {
      if (x == 0 && y == 0) {
        continue;
      }
      ivec2 at = clamp(pixel + ivec2(x, y), ivec2(0), last);
      float same = abs(oe_view_depth(texelFetch(OE_depth, at, 0).r) - here) < apart ? 1.0 : 0.0;
      sum += texelFetch(OE_occlusion, at, 0).r * same;
      count += same;
    }
  }
  frag_occlusion = sum / count;
}
