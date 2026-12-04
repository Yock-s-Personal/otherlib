/**
 * \file scripting/dotnet_bindings/physics_bindings.hpp
 * what C# asks of the scene's physics (Other.Physics, and a body's and a joint's verbs)
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_PHYSICS_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_PHYSICS_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// a hit as it crosses: Other.Physics.NativeHit has these in this order
    struct native_physics_hit {
      natural_t object = 0;
      float point[3] = {};
      float normal[3] = {};
      float distance = 0.f;
      nbool32 found = 0;
    };
    static_assert(sizeof(native_physics_hit) == 40, "Other.Physics.NativeHit is laid out as this is");

    /// shape is a query_shape::kind. line is origin, direction and how far: 7 numbers. of is
    ///  the shape's own: radius, half height, half extents and its turn as x y z w, 9 numbers
    nbool32 native_physics_cast(int32_t shape, const float* line, const float* of, uint32_t mask, nbool32 triggers, native_physics_hit* out_hit);
    /// how many there are, nearest first. as many as there is room for are written
    int32_t native_physics_cast_all(int32_t shape, const float* line, const float* of, uint32_t mask, nbool32 triggers, native_physics_hit* out_hits, int32_t room);
    /// the objects a shape at a place is in: how many, and as many as there is room for
    int32_t native_physics_overlap(int32_t shape, const float* at, const float* of, uint32_t mask, nbool32 triggers, natural_t* out_objects, int32_t room);

    /// the bits of the layers named, with ',' between. a name the project has not is
    ///  said in the log and left out
    uint32_t native_physics_mask(const char* names);
    /// the project's layers, a line each, in the order their bits are in
    const char* native_physics_layer_names();

    void native_physics_get_gravity(float* out_gravity);
    void native_physics_set_gravity(float x, float y, float z);

    /// pose is a place and a turn as x y z w: 7 numbers. false for an object with no body
    nbool32 native_physics_teleport(natural_t object_id, const float* pose, nbool32 keep_velocity);
    /// false for a body that is not kinematic
    nbool32 native_physics_move_kinematic(natural_t object_id, const float* pose);

    /// what the object's weld held through the last step, in newtons; 0 with none
    float native_physics_joint_force(natural_t object_id);
    nbool32 native_physics_joint_broken(natural_t object_id);

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_PHYSICS_BINDINGS_HPP
