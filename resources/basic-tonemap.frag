#include "shader-modules/basic-textured-quad-fragment.glsl"
#include "shader-modules/color-correction.glsl"
#include "shader-modules/focus.glsl"

in vec2 frag_tex_coords;
out vec4 frag_color;

/// the bright part of the picture, each level half the one before (bloom-source.frag,
/// bloom-down.comp), and how the picture is finished, which a scene's Post Effects says:
/// the bloom's strength, threshold, spread and levels; contrast, saturation and which
/// tone curve; what the light is multiplied by; the vignette's strength and size
uniform sampler2D OE_bloom_texture;
uniform vec4 OE_post_bloom;
uniform vec4 OE_post_grade;
uniform vec4 OE_post_filter;
uniform vec4 OE_post_finish;
/// what the camera's depth of field spreads (depth-of-field.frag), taken over the lit
/// picture where the camera has one: OE_post_focus says so
uniform sampler2D OE_focused_texture;
uniform vec4 OE_post_focus;
/// the lit picture with what moved spread along its way (motion-blur.frag), the depth of
/// field already in it: taken in its place where the view has motion blur
uniform sampler2D OE_moved_texture;
uniform vec4 OE_post_motion;
/// each view's exposure as its own picture asks for it (auto-exposure.comp), read in
/// place of the scene's where the scene asks: how far toward it, and the view's place
uniform sampler2D OE_exposure_texture;
uniform vec4 OE_post_exposure;

/// the glow at a place of the picture: the levels summed, the small ones for more the
/// wider the spread
vec3 oe_bloom(vec2 at) {
  int levels = min(int(OE_post_bloom.w), textureQueryLevels(OE_bloom_texture));
  float wider = mix(0.4, 1.6, OE_post_bloom.z);
  vec3 sum = vec3(0.0);
  float weights = 0.0;
  float weight = 1.0;
  for (int level = 0; level < levels; ++level) {
    /// four places about the pixel, half a texel of the level off: drawn up from one
    /// place alone, a small level shows its texels as squares
    vec2 off = 0.5 / vec2(textureSize(OE_bloom_texture, level));
    vec3 seen = textureLod(OE_bloom_texture, at + vec2(-off.x, -off.y), float(level)).rgb
              + textureLod(OE_bloom_texture, at + vec2(off.x, -off.y), float(level)).rgb
              + textureLod(OE_bloom_texture, at + vec2(-off.x, off.y), float(level)).rgb
              + textureLod(OE_bloom_texture, at + vec2(off.x, off.y), float(level)).rgb;
    sum += seen * 0.25 * weight;
    weights += weight;
    weight *= wider;
  }
  return sum / max(weights, 1e-4);
}

void main() {
  /// light less than none is a fault upstream, and the curves below are only right from
  ///  zero up: fed a negative they give back a bright colour, which is how one such fault
  ///  came to look like bands of red and green. it is shown as the black it is
  vec3 hdr = get_color(frag_tex_coords);
  if (OE_post_motion.x > 0.0) {
    hdr = textureLod(OE_moved_texture, frag_tex_coords, 0.0).rgb;
  } else if (OE_post_focus.y > 0.0) {
    hdr = oe_focused(OE_focused_texture, hdr, frag_tex_coords);
  }
  hdr = max(hdr, vec3(0.0));
  if (OE_post_bloom.x > 0.0) {
    hdr += oe_bloom(frag_tex_coords) * OE_post_bloom.x;
  }
  /// one curve, not two: the exposure is how bright the scene is taken to be, and the
  /// curve after it is what brings the brightest of it down into what a screen can show.
  /// with a curve for each the picture was flattened twice and its colours washed out
  float exposure = OE_post_exposure.x > 0.0 ? texelFetch(OE_exposure_texture, ivec2(int(OE_post_exposure.y), 0), 0).r : OE_exposure;
  hdr *= exposure * OE_post_filter.rgb;
  vec3 mapped = OE_post_grade.z < 0.5 ? oe_tonemap_aces(hdr) : OE_post_grade.z < 1.5 ? oe_tonemap_reinhard(hdr) : min(hdr, vec3(1.0));
  vec3 display = oe_linear_to_gamma(mapped, OE_gamma);
  /// contrast about the middle grey and saturation about each colour's own brightness,
  /// on what the screen is given: there a step looks the same size in the dark as in the light
  display = (display - 0.5) * OE_post_grade.x + 0.5;
  display = mix(vec3(dot(display, vec3(0.2126, 0.7152, 0.0722))), display, OE_post_grade.y);
  /// the corners darker: from the size's share of the way to a corner, to the corner
  float to_corner = length(frag_tex_coords * 2.0 - 1.0) / 1.41421356;
  display *= 1.0 - OE_post_finish.x * smoothstep(OE_post_finish.y, 1.0001, to_corner);
  frag_color = vec4(clamp(display, 0.0, 1.0), 1.0);
}
