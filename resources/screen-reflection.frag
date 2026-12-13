#include "shader-modules/camera.glsl"
#include "shader-modules/screen-depth.glsl"

/// what each place on the screen mirrors of what is drawn: a march across the screen
/// along the mirrored ray through the depth the geometry pass kept, to where the ray goes
/// behind what is drawn there. rgb is the lit colour at the meeting, times a, and a is how
/// sure the meeting is: nothing where the ray leaves the screen, turns back at the camera,
/// runs out its reach, or the surface is too rough to mirror a thing. where a is nothing
/// the sky's mirror image stays. only what is on the screen is met

in vec2 frag_tex_coords;
out vec4 frag_reflection;

uniform sampler2D OE_depth;
uniform sampler2D OE_normal;
/// a is the surface's roughness
uniform sampler2D OE_albedo;
uniform sampler2D OE_lit;
/// how far a ray goes, in the world's units
uniform float OE_screen_reflection_reach;
/// 0 is none of it, 1 all that is met
uniform float OE_screen_reflection_strength;
/// the roughness from which nothing is mirrored; whole below four tenths of it
uniform float OE_screen_reflection_rough;

const int OE_SSR_STEPS = 48;
const int OE_SSR_FINDS = 8;
/// steps are short near the place and long far from it: what a thing stands on is near
const float OE_SSR_SPREAD = 1.5;

/// how thick what is drawn is taken to be, seen from the ray: a ray further behind it
/// than this goes past it
float oe_thick(float z) {
  return 0.3 + 0.03 * abs(z);
}

void main() {
  ivec2 size = textureSize(OE_depth, 0);
  /// what this is written to may have fewer pixels than the picture (the pipeline's file
  /// divides it): the pixel of the picture that this one stands for
  ivec2 pixel = min(ivec2(frag_tex_coords * vec2(size)), size - 1);
  vec3 world_normal = texelFetch(OE_normal, pixel, 0).rgb;
  float rough = clamp(texelFetch(OE_albedo, pixel, 0).a, 0.08, 1.0);
  float smooth_enough = 1.0 - smoothstep(0.4 * OE_screen_reflection_rough, max(OE_screen_reflection_rough, 1e-3), rough);
  /// the sky has no surface
  if (OE_screen_reflection_strength <= 0.0 || smooth_enough <= 0.0 || dot(world_normal, world_normal) < 0.5) {
    frag_reflection = vec4(0.0);
    return;
  }

  vec3 n = normalize(mat3(view_matrix) * world_normal);
  vec3 place = oe_view_place((vec2(pixel) + 0.5) / vec2(size), oe_view_depth(texelFetch(OE_depth, pixel, 0).r));
  /// a camera that does not narrow with distance looks the same way everywhere
  vec3 from_eye = projection_matrix[2][3] != 0.0 ? normalize(place) : vec3(0.0, 0.0, -1.0);
  vec3 way = reflect(from_eye, n);
  /// a ray back at the camera meets the side of a thing the screen does not show
  float forward = 1.0 - smoothstep(0.15, 0.6, way.z);
  if (forward <= 0.0) {
    frag_reflection = vec4(0.0);
    return;
  }

  /// off the surface by what its depth is kept to, and not through the camera's near side
  vec3 start = place + n * (0.01 + 0.003 * abs(place.z));
  float reach = OE_screen_reflection_reach;
  if (way.z > 0.0) {
    reach = min(reach, max((-camera_near_clip() - start.z) / way.z, 0.0) * 0.98);
  }
  vec3 end = start + way * reach;

  /// across the screen a place's x, y and z over w and 1 over w all go evenly
  vec4 h0 = projection_matrix * vec4(start, 1.0);
  vec4 h1 = projection_matrix * vec4(end, 1.0);
  float k0 = 1.0 / h0.w;
  float k1 = 1.0 / h1.w;
  vec2 p0 = (h0.xy * k0 * 0.5 + 0.5) * vec2(size);
  vec2 across = (h1.xy * k1 * 0.5 + 0.5) * vec2(size) - p0;
  float z0 = start.z * k0;
  float z1 = end.z * k1;

  /// no further than the screen's edge
  float last = 1.0;
  if (across.x != 0.0) {
    last = min(last, ((across.x > 0.0 ? float(size.x) : 0.0) - p0.x) / across.x);
  }
  if (across.y != 0.0) {
    last = min(last, ((across.y > 0.0 ? float(size.y) : 0.0) - p0.y) / across.y);
  }
  float pixels = max(abs(across.x), abs(across.y)) * last;
  if (pixels < 1.0) {
    frag_reflection = vec4(0.0);
    return;
  }
  int steps = min(int(pixels), OE_SSR_STEPS);

  float met = -1.0;
  float shallow = 1.0;
  float t_before = 0.0;
  /// a ray that is behind what is drawn and met nothing there is out of sight: it meets
  /// nothing until it has come before what is drawn again
  bool hidden = false;
  ivec2 at = pixel;
  for (int i = 1; i <= steps; ++i) {
    float t = last * pow(float(i) / float(steps), OE_SSR_SPREAD);
    float z = mix(z0, z1, t) / mix(k0, k1, t);
    at = clamp(ivec2(p0 + across * t), ivec2(0), size - 1);
    float kept = texelFetch(OE_depth, at, 0).r;
    float drawn = oe_view_depth(kept);
    /// behind what is drawn here, having been before what was drawn a step ago: the ray
    /// went behind something in this step. how far behind it is here says nothing of
    /// whether it met it, on a floor seen from low over it: that is asked where it went
    bool behind = kept > 0.0 && kept < 1.0 && z <= drawn;
    if (behind && !hidden) {
      /// where between the last step and this one the ray first goes behind
      float before = t_before;
      float after = t;
      for (int f = 0; f < OE_SSR_FINDS; ++f) {
        float mid = 0.5 * (before + after);
        ivec2 mid_at = clamp(ivec2(p0 + across * mid), ivec2(0), size - 1);
        float mid_z = mix(z0, z1, mid) / mix(k0, k1, mid);
        if (mid_z <= oe_view_depth(texelFetch(OE_depth, mid_at, 0).r)) {
          after = mid;
        } else {
          before = mid;
        }
      }
      at = clamp(ivec2(p0 + across * after), ivec2(0), size - 1);
      vec3 met_normal = texelFetch(OE_normal, at, 0).rgb;
      float met_z = mix(z0, z1, after) / mix(k0, k1, after);
      float met_drawn = oe_view_depth(texelFetch(OE_depth, at, 0).r);
      /// a thing's far side is not on the screen, the sky is not a thing, and a ray
      /// well behind what is drawn has gone past it: the march goes on
      if (dot(met_normal, met_normal) >= 0.5 && dot(mat3(view_matrix) * met_normal, way) < 0.0 && met_drawn - met_z < oe_thick(met_drawn)) {
        met = after;
        /// the further behind what is drawn the less sure: it is the side of the thing
        /// the screen shows that is taken for the side the ray would meet
        shallow = 1.0 - smoothstep(0.35, 1.0, (met_drawn - met_z) / oe_thick(met_drawn));
        break;
      }
    }
    hidden = behind;
    t_before = t;
  }
  if (met < 0.0) {
    frag_reflection = vec4(0.0);
    return;
  }

  /// nothing at the screen's edge, where what would be met next is not drawn, and at the
  /// end of the reach
  vec2 where = (vec2(at) + 0.5) / vec2(size);
  vec2 inside = smoothstep(vec2(0.0), vec2(0.08), where) * (1.0 - smoothstep(vec2(0.92), vec2(1.0), where));
  /// how far along its reach the ray met it: the march goes evenly across the screen, not
  /// along the ray
  float gone = met * k1 / mix(k0, k1, met);
  float sure = inside.x * inside.y * forward * smooth_enough * shallow * (1.0 - smoothstep(0.85, 1.0, gone)) * clamp(OE_screen_reflection_strength, 0.0, 1.0);
  frag_reflection = vec4(texelFetch(OE_lit, at, 0).rgb * sure, sure);
}
