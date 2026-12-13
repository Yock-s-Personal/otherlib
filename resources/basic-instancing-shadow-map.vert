#include "shader-modules/basic-geometry.glsl"
#include "shader-modules/simulation-environment.glsl"
#include "shader-modules/basic-lighting.glsl"

/// for a surface shader that fills its own: see basic-shadow-map.frag
#ifdef OE_SURFACE_FRAGMENT
  out vec3 world_position;
  out vec3 world_normal;
#endif

void main() {
  set_instance_id();
  vec4 in_world = get_instance_model_matrix() * get_bone_transform() * get_local_position();
  gl_Position = OE_light_space_matrix * in_world;
#ifdef OE_SURFACE_FRAGMENT
  world_position = in_world.xyz;
  world_normal = transpose(inverse(mat3(get_instance_model_matrix()))) * transpose(inverse(mat3(get_bone_transform()))) * get_normal().xyz;
#endif
}