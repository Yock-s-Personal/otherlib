#include "shader-modules/basic-geometry.glsl"
#include "shader-modules/simulation-environment.glsl"
#include "shader-modules/basic-lighting.glsl"

void main() {
  set_instance_id();
  gl_Position = OE_light_space_matrix * models[gl_InstanceID] * get_bone_transform() * vec4(OE_position, 1.0);
}