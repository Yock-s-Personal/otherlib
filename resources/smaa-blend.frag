uniform sampler2D OE_color;     // slot 0 - tonemapped LDR image
uniform sampler2D OE_weights;   // slot 1 - blend weights from smaa-weights

#define SMAA_RT_METRICS vec4(1.0 / vec2(textureSize(OE_color, 0)), vec2(textureSize(OE_color, 0)))
#define SMAA_GLSL_4
#define SMAA_PRESET_HIGH
#define SMAA_INCLUDE_VS 0
#include "shader-modules/smaa.glsl"

in vec2 frag_tex_coords;
in vec4 v_offset;
out vec4 frag_color;

/// a scene's Post Effects: the vignette's strength and size, the film grain's strength,
/// and a number that is another every frame
uniform vec4 OE_post_finish;

void main() {
  frag_color = SMAANeighborhoodBlendingPS(frag_tex_coords, v_offset, OE_color, OE_weights);
  /// the grain goes in here, after the edges are smoothed: before, it would be taken for
  /// edges and smoothed away. another pattern each frame, as film's is
  if (OE_post_finish.z > 0.0) {
    /// whole numbers stirred: a sine of large numbers leaves stripes in the pattern
    uint stirred = uint(gl_FragCoord.x) * 1973u + uint(gl_FragCoord.y) * 9277u + uint(OE_post_finish.w) * 26699u;
    stirred = (stirred ^ 61u) ^ (stirred >> 16);
    stirred *= 9u;
    stirred ^= stirred >> 4;
    stirred *= 0x27d4eb2du;
    stirred ^= stirred >> 15;
    float speck = float(stirred & 0xffffu) / 65535.0 - 0.5;
    frag_color.rgb = clamp(frag_color.rgb + speck * OE_post_finish.z * 0.2, 0.0, 1.0);
  }
}