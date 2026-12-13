#include "shader-modules/basic-material.glsl"

/// only a shader built for a surface that fills its own: what it says it covers, and
/// what it leaves out, are its shadow's
#ifdef OE_SURFACE_FRAGMENT
  in vec3 world_position;
  in vec3 world_normal;
#endif

void main() {
#ifdef OE_SURFACE_FRAGMENT
  float covers = oe_surface_of(world_normal, vec3(0.0), world_position).alpha;
#else
  float covers = material_base_color().a;
#endif
  /// a cutout casts the shadow of what is left of it
  if (material_cut_away(covers)) {
    discard;
  }
}
