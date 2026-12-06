/**
 * \file scripting/script_camera.hpp
 *
 * the camera the scene scripts are in is seen through, and the picture the game is drawn
 * in, as a script asks them: which object the main camera is, a point of the picture as
 * a line into the world, a point of the world in the picture. every script language asks
 * these and nothing of its own
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_CAMERA_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_CAMERA_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "math/ray.hpp"

namespace other {
  namespace detail {

    /// the picture a game is drawn in is the driver's. where no driver draws one, which
    ///  is the test suite, a size can be put in its place; nothing gives the driver's back
    void set_view_size_for_bindings(const opt<glm::vec2>& size);

  }  // namespace detail

  namespace script_camera {

    /// the object the scene is drawn from. 0 where there is no scene, or it has none
    natural_t main_camera();
    /// false for an object the scene has not, or one with no camera
    bool set_main_camera(natural_t object);

    /// the size of the picture the game is drawn in: the window's in a game, the Game
    ///  View's in the editor. it is the picture the pointer's place is told in. 0 0 where
    ///  nothing draws one
    glm::vec2 view_size();

    /// of the main camera where the object is 0, and of that object's camera otherwise.
    ///  nothing where there is no such camera or no picture
    opt<ray> screen_ray(natural_t camera_object, const glm::vec2& point);
    /// x and y from the picture's top left, z how far in front of the camera: below 0 behind
    opt<glm::vec3> world_to_screen(natural_t camera_object, const glm::vec3& point);

    /// the scene is drawn from that object's camera into a texture a script made, each
    ///  frame from the next; asset 0 stops it. false for an object with no camera, and for
    ///  an asset that is no texture a script made
    bool set_target(natural_t camera_object, natural_t texture_asset);
    /// the texture's asset. 0 for none, and for an object with no camera
    natural_t target(natural_t camera_object);

  }  // namespace script_camera
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_CAMERA_HPP
