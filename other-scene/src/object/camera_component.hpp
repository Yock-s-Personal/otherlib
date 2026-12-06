/**
 * \file object/camera_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_CAMERA_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_CAMERA_COMPONENT_HPP

#include "serialization/reflection.hpp"

#include "renderer/camera.hpp"

namespace other {

  struct camera_component {
    camera camera;
    /// a texture a script made, which the scene is drawn into from this camera each frame.
    ///  0 for none. it is the play's own: not saved, and gone when the play stops
    natural_t target_asset_id = 0;
  };

  struct camera_component_lua_proxy {
    camera_component* native_pointer = nullptr;
  };

}  // namespace other

OTHER_REFLECT(
  other::camera_component,
  field(camera, other::attr::serializable("Camera")))

#endif  // OTHER_SCENE_OBJECT_CAMERA_COMPONENT_HPP