/**
 * \file scripting/dotnet_bindings/component_bindings.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_COMPONENT_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_COMPONENT_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/native_string.hpp"
#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    void native_transform_get_world_matrix(natural_t id, float* out_matrix);
    /// where an object is in the world, whatever it is under. out_position and out_scale
    ///  are three floats, out_rotation four (x y z w). an id that is no object reads as
    ///  the origin, no rotation and a scale of one, and is not set
    void native_transform_get_world_position(natural_t id, float* out_position);
    void native_transform_set_world_position(natural_t id, float x, float y, float z);
    void native_transform_get_world_rotation(natural_t id, float* out_rotation);
    void native_transform_set_world_rotation(natural_t id, float x, float y, float z, float w);
    void native_transform_get_world_scale(natural_t id, float* out_scale);
    /// which: 0 forward, 1 right, 2 up
    void native_transform_get_axis(natural_t id, int32_t which, float* out_axis);
    /// what: 0 a point to the world, 1 a point back, 2 a direction to the world, 3 a direction back
    void native_transform_carry(natural_t id, int32_t what, float x, float y, float z, float* out_carried);
    void native_transform_look_at(natural_t id, float x, float y, float z, float up_x, float up_y, float up_z);
    void native_transform_move(natural_t id, float x, float y, float z);
    void native_transform_turn(natural_t id, float x, float y, float z, float degrees);

    int32_t native_render_component_get_num_vertices(natural_t object_id);
    int32_t native_render_component_get_num_indices(natural_t object_id);
    const char* native_render_component_get_mesh_name(natural_t object_id);
    void native_render_component_fetch_mesh(natural_t object_id, float* out_vertex_data, int32_t* out_num_vertices, int32_t* out_index_data, int32_t* out_num_indices);

    /// materials are assets now: scripts assign a material file's path, parameter poking is a
    ///  material-asset edit (deferred with the material editor)
    const char* native_render_component_get_material_path(natural_t object_id);
    void native_render_component_set_material_path(natural_t object_id, const char* path);

    /// clips are assets: scripts assign a .oanim path ("" = fall back to the component's
    ///  embedded clip name); reads return the current asset's load path
    const char* native_animation_component_get_clip_path(natural_t object_id);
    void native_animation_component_set_clip_path(natural_t object_id, const char* path);

    /// physics settings accessors write the AUTHORED component settings; the scene's
    ///  revalidation pass reconciles the live body on the next frame
    uint32_t native_physics_component_get_body_type(natural_t object_id);
    void native_physics_component_set_body_type(natural_t object_id, uint32_t body_type);
    float native_physics_component_get_mass(natural_t object_id);
    void native_physics_component_set_mass(natural_t object_id, float mass);
    uint32_t native_physics_component_get_is_trigger(natural_t object_id);
    void native_physics_component_set_is_trigger(natural_t object_id, uint32_t is_trigger);

    /// runtime body verbs against the live body (kinematic/static bodies warn-and-ignore forces)
    void native_physics_component_get_linear_velocity(natural_t object_id, float* out_velocity);
    void native_physics_component_set_linear_velocity(natural_t object_id, float x, float y, float z);
    void native_physics_component_get_angular_velocity(natural_t object_id, float* out_velocity);
    void native_physics_component_set_angular_velocity(natural_t object_id, float x, float y, float z);
    /// a character controller goes by that much at its next step, and is thrown at that
    ///  speed. nothing for an object that has none
    void native_character_move(natural_t object_id, float x, float y, float z);
    void native_character_launch(natural_t object_id, float x, float y, float z);
    /// what its last step left: true when it stands on something, with how fast it went,
    ///  which way that ground faces, and the object it is (0 for none)
    nbool32 native_character_state(natural_t object_id, float* out_velocity, float* out_ground_normal, natural_t* out_ground_object);

    void native_physics_component_add_force(natural_t object_id, float x, float y, float z);
    void native_physics_component_add_impulse(natural_t object_id, float x, float y, float z);
    void native_physics_component_add_torque(natural_t object_id, float x, float y, float z);

    /// closest-hit raycast against the active scene's physics world; returns 0 on miss
    uint32_t native_physics_raycast(float ox, float oy, float oz, float dx, float dy, float dz, float max_distance,
                                    natural_t* out_object, float* out_point, float* out_normal, float* out_distance);

    /// camera pose verbs write the camera struct directly - the primary camera renders
    ///  from camera.position/direction (the "main-camera" tag), not the object transform
    void native_camera_component_get_position(natural_t object_id, float* out_position);
    void native_camera_component_look_from(natural_t object_id, float x, float y, float z);
    void native_camera_component_get_direction(natural_t object_id, float* out_direction);
    void native_camera_component_look_at(natural_t object_id, float x, float y, float z);
    void native_camera_component_look(natural_t object_id, float px, float py, float pz, float tx, float ty, float tz);
    float native_camera_component_get_fov(natural_t object_id);
    void native_camera_component_set_fov(natural_t object_id, float fov);
    void native_camera_component_get_projection(natural_t object_id, uint32_t* out_projection, float* out_size);
    void native_camera_component_set_projection(natural_t object_id, uint32_t projection, float size);
    void native_camera_component_get_clip_planes(natural_t object_id, float* out_near, float* out_far);
    void native_camera_component_set_clip_planes(natural_t object_id, float near_plane, float far_plane);
    void native_camera_component_get_focus(natural_t object_id, float* out_defocus_angle, float* out_focus_dist);
    void native_camera_component_set_focus(natural_t object_id, float defocus_angle, float focus_dist);

    /// light accessors; point positions are local offsets (world-transformed at light
    ///  collection), direction lights keep the TO-the-light convention
    void native_point_light_get_position(natural_t object_id, float* out_position);
    void native_point_light_set_position(natural_t object_id, float x, float y, float z);
    void native_point_light_get_color(natural_t object_id, float* out_color);
    void native_point_light_set_color(natural_t object_id, float r, float g, float b, float a);
    void native_direction_light_get_direction(natural_t object_id, float* out_direction);
    void native_direction_light_set_direction(natural_t object_id, float x, float y, float z);
    void native_direction_light_get_color(natural_t object_id, float* out_color);
    void native_direction_light_set_color(natural_t object_id, float r, float g, float b, float a);

    /// audio clips are assets too: scripts assign a .wav/.mp3 path ("" clears)
    const char* native_audio_source_get_clip_path(natural_t object_id);
    void native_audio_source_set_clip_path(natural_t object_id, const char* path);

    /// fire-and-forget + bus control on the audio environment; no-ops when audio is inert
    void native_audio_play_one_shot(const char* path, float x, float y, float z, float volume, float pitch, uint32_t bus, nbool32 ignore_time_scale);
    void native_audio_set_bus_volume(uint32_t bus, float volume);
    float native_audio_get_bus_volume(uint32_t bus);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_COMPONENT_BINDINGS_HPP