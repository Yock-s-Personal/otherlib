#include "shader-modules/basic-geometry.glsl"

out vec3 world_position;
out vec3 world_normal;
/// not made a unit: a mesh with no tangents has zeros here, and the fragment stage tells by that
out vec3 world_tangent;
/// where the vertex is in the picture and where it was the frame before: how far the
/// pixel moved. both nothing in a view that asks for none
out vec4 clip_now;
out vec4 clip_before;

/// each instance's matrix of the frame before, at its place in instances, and each posed
/// object's bone matrices of that frame at the places of this frame's. read only in a
/// view whose picture is blurred by what moved
layout (std430) readonly buffer instance_before_buffer {
  mat4 instances_before[];
};
layout (std430) readonly buffer palette_before_buffer {
  mat4 palettes_before[];
};
/// the share of the frame's movement that is spread. 0: none, and nothing here is read
uniform vec4 OE_post_motion = vec4(0.0);
/// the camera's matrix of the frame before
uniform mat4 OE_view_before = mat4(1.0);

/// get_bone_transform with the pose of the frame before
mat4 bone_transform_before() {
  if (!has_bones()) {
    return mat4(1.f);
  }

  ivec2 range = instances[instance_index()].place.xy;
  mat4 bone_transform = mat4(0.f);
  bool influenced = false;

  for (int i = 0; i < MAX_VERTEX_BONE_INFLUENCE; ++i) {
    int id = int(OE_bone_ids[i]);
    if (id < 0 || id >= range.y) {
      continue;
    }
    bone_transform += palettes_before[range.x + id] * OE_bone_weights[i];
    influenced = true;
  }

  return influenced ? bone_transform : mat4(1.f);
}

void main() {
  set_instance_id();

  mat4 model_matrix = get_instance_model_matrix();
  mat3 normal_mat = transpose(inverse(mat3(model_matrix)));

  mat4 bone_transform = get_bone_transform();
  mat3 bone_normal = transpose(inverse(mat3(bone_transform)));

  vec4 skinned_world_pos = model_matrix * bone_transform * get_local_position();
  world_position = skinned_world_pos.xyz;
  world_normal = normalize(normal_mat * bone_normal * get_normal().xyz);
  world_tangent = mat3(model_matrix) * mat3(bone_transform) * OE_tangent;
  gl_Position = get_camera_matrix() * vec4(skinned_world_pos.xyz, 1);

  clip_now = vec4(0.0);
  clip_before = vec4(0.0);
  if (OE_post_motion.x > 0.0) {
    vec4 was = instances_before[instance_index()] * bone_transform_before() * get_local_position();
    clip_now = gl_Position;
    clip_before = OE_view_before * vec4(was.xyz, 1.0);
  }
}