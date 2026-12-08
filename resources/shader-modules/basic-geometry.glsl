#include "shader-modules/camera.glsl"

layout (location = 0) in vec3 OE_position;
layout (location = 1) in vec3 OE_normal;
layout (location = 2) in vec3 OE_tangent;
layout (location = 3) in vec3 OE_bitangent;
layout (location = 4) in vec2 OE_tex_coords;
/// the vertex stream is all floats and every attribute binds as GL_FLOAT - an ivec4
///  here would read reinterpreted float bits. declare what arrives; cast per use
layout (location = 5) in vec4 OE_bone_ids;
layout (location = 6) in vec4 OE_bone_weights;

/// one thing drawn this frame. place: x = the first matrix of its pose in palettes, y = how
///  many joints (0 is not posed), z = which of the frame's materials it is drawn with, w = 1
///  for one no shadow falls on
struct instance {
  mat4 model;
  vec4 tint;
  ivec4 place;
};

/// every instance of the frame, those of one draw side by side: a draw says where its own
///  begin (gl_BaseInstance)
layout (std430) readonly buffer instance_buffer {
  instance instances[];
};

/// every posed object's bone matrices this frame, one object after another
layout (std430) readonly buffer palette_buffer {
  mat4 palettes[];
};

/// what the view that is being drawn draws of them: each draw's instances that are in it,
///  side by side, as places in instances. a pass that is tested against nothing has no list
layout (std430) readonly buffer visible_buffer {
  uint visible[];
};

/// 1 when the draw is a stretch of visible, set by the engine for a pass that binds the list.
///  0 when it is a stretch of instances itself
uniform int OE_culled = 0;

int instance_index() {
  int place = gl_BaseInstance + gl_InstanceID;
  return OE_culled != 0 ? int(visible[place]) : place;
}

bool has_bones() {
  return instances[instance_index()].place.y > 0;
}

flat out int OE_material_index;
flat out vec4 OE_instance_tint;
/// the instance's place.w: a fragment stage that reads it declares it
flat out int OE_instance_flags;
out vec2 OE_frag_uv;

/// what the fragment stage needs of the instance: its material's place and its tint, and the
/// uv for the material's texture slots
void set_instance_id() {
  OE_material_index = instances[instance_index()].place.z;
  OE_instance_flags = instances[instance_index()].place.w;
  OE_instance_tint = instances[instance_index()].tint;
  OE_frag_uv = OE_tex_coords;
}

mat4 get_instance_model_matrix() {
  return instances[instance_index()].model;
}

vec4 get_local_position() {
  return vec4(OE_position, 1.0);
}

vec4 get_world_position() {
  return get_instance_model_matrix() * get_local_position();
}

mat4 get_instance_mvp_matrix() {
  return get_camera_matrix() * get_instance_model_matrix();
}

vec4 get_normal() {
  return vec4(OE_normal, 1.0);
}

mat4 get_bone_transform() {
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
    bone_transform += palettes[range.x + id] * OE_bone_weights[i];
    influenced = true;
  }

  /// uninfluenced vertices keep bind pose instead of collapsing through mat4(0)
  return influenced ? bone_transform : mat4(1.f);
}