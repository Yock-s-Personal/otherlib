#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"
#include "shader-modules/fog.glsl"

/// the lit picture with what the screen mirrors in place of the sky's mirror image, by how
/// sure each meeting is. what was met may be made at fewer pixels than the picture has:
/// each pixel takes it from the four made nearest, and from more round them the rougher
/// its surface, and only from those of its own surface

in vec2 frag_tex_coords;
out vec4 frag_color;

uniform sampler2D OE_lit;
/// rgb is the part of the lit picture that was the sky's mirror image; a is 0 where
/// nothing is lit (the sky, an unlit surface)
uniform sampler2D OE_sky_mirror;
/// rgb times a, and a how sure the meeting is
uniform sampler2D OE_reflection;
/// a is the surface's roughness
uniform sampler2D OE_albedo;
/// a is how much of a metal the surface is
uniform sampler2D OE_normal;
uniform sampler2D OE_depth;
/// the roughness from which nothing is mirrored, as the march has it: such a surface is
/// left as it was lit
uniform float OE_screen_reflection_rough;

const int OE_SSR_TAPS = 6;
/// how many pixels of the picture wide the smoothing is at a roughness of 1
const float OE_SSR_SMEAR = 28.0;

/// 1 where the pixel a made one stands for is of the surface at the pixel being drawn: as
/// far off and turned the same way. the floor does not take what a ball on it mirrors
float oe_same_surface(ivec2 made_at, vec2 ratio, ivec2 size, float here, vec3 normal) {
  ivec2 stands = min(ivec2((vec2(made_at) + 0.5) * ratio), size - 1);
  float apart = abs(oe_view_depth(texelFetch(OE_depth, stands, 0).r) - here);
  return apart < 0.02 * abs(here) + 0.05 && dot(texelFetch(OE_normal, stands, 0).rgb, normal) > 0.9 ? 1.0 : 0.0;
}

void main() {
  ivec2 size = textureSize(OE_lit, 0);
  ivec2 pixel = ivec2(gl_FragCoord.xy);
  vec4 lit = texelFetch(OE_lit, pixel, 0);
  vec4 sky_part = texelFetch(OE_sky_mirror, pixel, 0);
  vec4 albedo = texelFetch(OE_albedo, pixel, 0);
  float rough = clamp(albedo.a, 0.08, 1.0);
  if (sky_part.a < 0.5 || rough >= OE_screen_reflection_rough) {
    frag_color = lit;
    return;
  }

  vec4 normal_metal = texelFetch(OE_normal, pixel, 0);
  float here = oe_view_depth(texelFetch(OE_depth, pixel, 0).r);

  ivec2 made = textureSize(OE_reflection, 0);
  vec2 ratio = vec2(size) / vec2(made);
  vec2 spot = (vec2(pixel) + 0.5) / ratio - 0.5;
  ivec2 corner = ivec2(floor(spot));
  vec2 along = spot - vec2(corner);
  vec4 met = vec4(0.0);
  float weight = 0.0;
  for (int j = 0; j < 4; ++j) {
    ivec2 off = ivec2(j & 1, j >> 1);
    ivec2 at = clamp(corner + off, ivec2(0), made - 1);
    float share = (off.x == 1 ? along.x : 1.0 - along.x) * (off.y == 1 ? along.y : 1.0 - along.y) + 0.01;
    share *= oe_same_surface(at, ratio, size, here, normal_metal.rgb);
    met += texelFetch(OE_reflection, at, 0) * share;
    weight += share;
  }
  float wide = (rough - 0.08) * OE_SSR_SMEAR;
  if (wide >= 2.0 * ratio.x) {
    for (int i = 0; i < OE_SSR_TAPS; ++i) {
      float about = float(i) * 2.39996323;
      vec2 off = vec2(cos(about), sin(about)) * (sqrt((float(i) + 0.5) / float(OE_SSR_TAPS)) * wide);
      ivec2 at = clamp(ivec2((vec2(pixel) + 0.5 + off) / ratio), ivec2(0), made - 1);
      float share = 0.5 * oe_same_surface(at, ratio, size, here, normal_metal.rgb);
      met += texelFetch(OE_reflection, at, 0) * share;
      weight += share;
    }
  }
  /// none of its own surface near it: the sky's image stays
  met = weight > 0.0 ? met / weight : vec4(0.0);

  /// what a surface mirrors and how much: as the shading has it for the sky's image
  vec3 n = normalize(mat3(view_matrix) * normal_metal.rgb);
  vec3 place = oe_view_place((vec2(pixel) + 0.5) / vec2(size), here);
  vec3 to_eye = projection_matrix[2][3] != 0.0 ? -normalize(place) : vec3(0.0, 0.0, 1.0);
  vec3 f0 = mix(vec3(0.04), albedo.rgb, normal_metal.a);
  vec3 mirror = f0 + (max(vec3(1.0 - rough), f0) - f0) * pow(1.0 - max(dot(n, to_eye), 0.0), 5.0);

  /// the fog before the surface hides what it mirrors as it hides its own light: the
  /// sky's image came here with that taken off already
  float clear = 1.0 - oe_fog_cover(camera_position.xyz, (inverse(view_matrix) * vec4(place, 1.0)).xyz);
  frag_color = vec4(max(lit.rgb + mirror * met.rgb * clear - sky_part.rgb * met.a, vec3(0.0)), lit.a);
}
