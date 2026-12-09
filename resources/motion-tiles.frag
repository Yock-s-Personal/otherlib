#include "shader-modules/camera.glsl"
#include "shader-modules/motion.glsl"

/// the fastest movement in each square of 16 pixels of the picture, in pixels a frame:
/// where motion-blur.frag learns that something near a pixel moves across it. run only
/// in a view with motion blur

in vec2 frag_tex_coords;
out vec4 frag_color;

/// how far each pixel moved (the geometry pass's sixth target)
uniform sampler2D OE_moved;

/// a square's side: what the pipeline's file divides this pass's target by
const int OE_MOTION_TILE = 16;

void main() {
  ivec2 size = textureSize(OE_moved, 0);
  ivec2 first = ivec2(gl_FragCoord.xy) * OE_MOTION_TILE;
  vec2 fastest = vec2(0.0);
  float most = 0.0;
  bool sky = false;
  for (int y = 0; y < OE_MOTION_TILE; ++y) {
    for (int x = 0; x < OE_MOTION_TILE; ++x) {
      vec4 kept = texelFetch(OE_moved, min(first + ivec2(x, y), size - 1), 0);
      if (!oe_drawn(kept)) {
        sky = true;
        continue;
      }
      vec2 pixels = kept.rg * vec2(size);
      float far = dot(pixels, pixels);
      if (far > most) {
        most = far;
        fastest = pixels;
      }
    }
  }
  /// the sky moves alike over so small a square: once, from its middle
  if (sky) {
    vec2 pixels = oe_sky_moved((vec2(first) + 0.5 * float(OE_MOTION_TILE)) / vec2(size)) * vec2(size);
    if (dot(pixels, pixels) > most) {
      fastest = pixels;
    }
  }
  frag_color = vec4(fastest, 0.0, 1.0);
}
