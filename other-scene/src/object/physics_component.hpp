/**
 * \file object/physics_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_PHYSICS_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_PHYSICS_COMPONENT_HPP

#include "math/definitions.hpp"
#include "serialization/reflection.hpp"

#include "model/model_source.hpp"
#include "physics_world/physics_body.hpp"

namespace other {

  struct physics_shape;

  struct physics_component {
    physics_body* body = nullptr;
    physics_shape* shape = nullptr;
    /// the model a hull, a mesh or a fitted box was last made from: when the object has
    ///  another, the shape is made again (scene::revalidate_physics). held, so that no
    ///  later model can be made where it was and be taken for it
    ref<model_source> shape_model = nullptr;

    physics_body::settings settings;

    /// where the scene last put the object for its body, and the scale its shape was last
    ///  found right at. while a body rests and these still hold, a frame has nothing to
    ///  work out for it (scene::sync_physics_transforms, scene::revalidate_physics)
    bool shown = false;
    glm::vec3 shown_position = {};
    glm::quat shown_rotation = { 1.f, 0.f, 0.f, 0.f };
    bool scale_checked = false;
    glm::vec3 checked_scale = { 1.f, 1.f, 1.f };

    physics_component() = default;
    physics_component(const physics_body::settings& settings) : settings(settings) {}
  };

}  // namespace other

OTHER_REFLECT(
  other::physics_component,
  field(settings, other::attr::serializable("Physics Settings")))

#endif  // OTHER_SCENE_OBJECT_PHYSICS_COMPONENT_HPP