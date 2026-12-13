uniform sampler2D OE_color;     // slot 0 - tonemapped LDR image
uniform sampler2D OE_weights;   // slot 1 - blend weights from smaa-weights
uniform sampler2D OE_temporal;  // slot 2 - the temporal anti-aliasing's picture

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
/// which anti-aliasing the view is drawn with: 0 none, 1 FXAA, 2 SMAA, 3 temporal. this
/// is the last pass of each: it draws the picture that is shown
uniform vec4 OE_post_aliasing = vec4(2.0, 0.0, 0.0, 0.0);

float oe_brightness(vec3 color) {
  return dot(color, vec3(0.299, 0.587, 0.114));
}

/// FXAA in its short form: where the brightness of the four pixels cornerwise about a
/// place says there is an edge, the picture is blended along it
vec3 oe_fxaa(vec2 at) {
  vec2 pixel = 1.0 / vec2(textureSize(OE_color, 0));
  vec3 here = textureLod(OE_color, at, 0.0).rgb;
  float low_left = oe_brightness(textureLod(OE_color, at + vec2(-1.0, -1.0) * pixel, 0.0).rgb);
  float low_right = oe_brightness(textureLod(OE_color, at + vec2(1.0, -1.0) * pixel, 0.0).rgb);
  float high_left = oe_brightness(textureLod(OE_color, at + vec2(-1.0, 1.0) * pixel, 0.0).rgb);
  float high_right = oe_brightness(textureLod(OE_color, at + vec2(1.0, 1.0) * pixel, 0.0).rgb);
  float middle = oe_brightness(here);
  float least = min(middle, min(min(low_left, low_right), min(high_left, high_right)));
  float most = max(middle, max(max(low_left, low_right), max(high_left, high_right)));
  /// too little between them to be an edge that is seen
  if (most - least < max(0.0312, most * 0.125)) {
    return here;
  }
  /// the brightness changes most across an edge: the blend goes the other way, along it
  vec2 along = vec2(-((low_left + low_right) - (high_left + high_right)), (low_left + high_left) - (low_right + high_right));
  float steady = max((low_left + low_right + high_left + high_right) * 0.03125, 0.0078125);
  along = clamp(along / (min(abs(along.x), abs(along.y)) + steady), vec2(-8.0), vec2(8.0)) * pixel;
  vec3 narrow = 0.5 * (textureLod(OE_color, at - along / 6.0, 0.0).rgb + textureLod(OE_color, at + along / 6.0, 0.0).rgb);
  vec3 wide = 0.5 * narrow + 0.25 * (textureLod(OE_color, at - along * 0.5, 0.0).rgb + textureLod(OE_color, at + along * 0.5, 0.0).rgb);
  /// the wide blend has reached past the edge where it is darker or brighter than
  /// anything about the place
  float reached = oe_brightness(wide);
  return reached < least || reached > most ? narrow : wide;
}

void main() {
  int which = int(OE_post_aliasing.x + 0.5);
  if (which == 2) {
    frag_color = SMAANeighborhoodBlendingPS(frag_tex_coords, v_offset, OE_color, OE_weights);
  } else if (which == 3) {
    frag_color = vec4(textureLod(OE_temporal, frag_tex_coords, 0.0).rgb, 1.0);
  } else if (which == 1) {
    frag_color = vec4(oe_fxaa(frag_tex_coords), 1.0);
  } else {
    frag_color = vec4(textureLod(OE_color, frag_tex_coords, 0.0).rgb, 1.0);
  }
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