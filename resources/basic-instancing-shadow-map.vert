#include "shader-modules/basic-geometry.glsl"
#include "shader-modules/simulation-environment.glsl"
#include "shader-modules/basic-lighting.glsl"

void main() {
  set_instance_id();
  gl_Position = OE_light_space_matrix * get_instance_model_matrix() * get_bone_transform() * vec4(OE_position, 1.0);
}