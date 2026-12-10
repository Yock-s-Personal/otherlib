/**
 * \file renderer/camera.hpp
 */
#ifndef OTHER_RENDERER_RENDERER_CAMERA_HPP
#define OTHER_RENDERER_RENDERER_CAMERA_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "math/frustum.hpp"
#include "math/orthonormal_basis.hpp"
#include "math/ray.hpp"
#include "serialization/reflection.hpp"

#include "renderer/gpu_structs.hpp"

#include "glm/fwd.hpp"

namespace other {

  /// how a camera lays out its picture: narrowing with distance, or the same size however far
  enum class camera_projection : uint8_t {
    PERSPECTIVE,
    ORTHOGRAPHIC,
  };

  /// how far ahead of a camera, along the way it looks, the thing at a pixel is: from the
  ///  depth the graphics API kept there (0 at the near plane, 1 at the far) and the
  ///  projection the picture was drawn with, of either kind
  float depth_ahead(const glm::mat4& projection, float kept);

  class camera {
   public:
    struct clip_planes {
      real_t near_plane = 0.01f;
      real_t far_plane = 100.f;
    } clip;

    void set_viewport_size(const glm::vec2& size);

    glm::vec3 center() const;

    float yaw() const;
    float pitch() const;
    float roll() const;
    glm::vec3 orientation() const;

    /// orthonormal basis vectors
    glm::vec3 forward() const;
    glm::vec3 up() const;
    glm::vec3 right() const;
    const orthonormal_basis& get_basis() const;

    void look_from(const glm::vec3& position);
    void look_at(const glm::vec3& target);
    void look(const glm::vec3& position, const glm::vec3& target);

    void adjust_look_orientation(real_t yaw, real_t pitch);

    void calculate_matrices(const glm::ivec2& window_size);
    glm::mat4& get_view_matrix();
    glm::mat4& get_projection_matrix(const glm::ivec2& window_size);

    const frustum& get_frustum() const {
      return cam_frustum;
    }

    /// a point of a picture of the size given, counted from its top left, as a line into
    ///  the world: from where the camera is, through what is drawn at that point
    ray screen_ray(const glm::vec2& point, const glm::vec2& picture) const;
    /// where a point of the world is drawn in such a picture: x and y from its top left,
    ///  z how far in front of the camera it is, below 0 for one behind it
    glm::vec3 world_to_screen(const glm::vec3& point, const glm::vec2& picture) const;

    gpu::camera_data to_gpu_data();

    bool orthographic() const {
      return projection == static_cast<uint32_t>(camera_projection::ORTHOGRAPHIC);
    }

    glm::vec3 position = glm::vec3(0.f, 0.f, 1.f);
    glm::vec3 direction = glm::vec3(0.f, 0.f, -1.f);
    glm::vec3 euler_angles = glm::vec3(0.f, 0.f, 0.f);
    glm::vec3 world_up = glm::vec3(0.f, 1.f, 0.f);
    orthonormal_basis basis = orthonormal_basis(glm::vec3(0.f, 0.f, -1.f), glm::vec3(0.f, 1.f, 0.f));

    glm::vec2 image_size = { 1920.f, 1080.f };  /// width, height

    /// its depth of field. the angle, in degrees, is how wide its lens is seen from where
    ///  it is focused: at 0 everything is sharp. the distance is how far before it that is
    real_t defocus_angle = 0;
    real_t focus_dist = 10;

    /// a camera_projection, as the number the reflection keeps
    uint32_t projection = static_cast<uint32_t>(camera_projection::PERSPECTIVE);
    /// half the height of what an orthographic one sees, in the world's units
    real_t size = 5.f;
    /// degrees, top to bottom. 60 is about what an eye takes a screen to be; at 90 a thing
    ///  near the picture's edge is drawn half as long again as the same thing in its middle
    real_t fov = 60.f;

    real_t sensitivity = 0.1f;
    bool constrain_pitch = true;

   private:
    glm::mat4 view_matrix = glm::mat4(1.f);
    glm::mat4 projection_matrix = glm::mat4(1.f);

    frustum cam_frustum;

    /// the picture's width over its height
    real_t aspect() const;
    glm::mat4 projection_for(real_t aspect) const;
  };

}  // namespace other

OTHER_REFLECT(
  other::camera,
  field(position, other::attr::serializable("Position"), other::attr::tooltip("Where it looks from, in the world.")),
  field(direction, other::attr::serializable("Direction"), other::attr::tooltip("The way it looks.")),
  field(euler_angles, other::attr::serializable("Euler Angles")),
  field(world_up, other::attr::serializable("World Up"), other::attr::tooltip("The way that is up in its picture.")),
  field(basis, other::attr::serializable("Basis")),

  field(defocus_angle, other::attr::serializable("Defocus Angle"), other::attr::clamp<float>(0.0f, 20.0f),
        other::attr::tooltip("Its depth of field, in degrees: how wide its lens is seen from the place it is focused on. At 0 everything is sharp and it costs nothing; 1 to 3 is a strong look.")),
  field(focus_dist, other::attr::serializable("Focus Distance"), other::attr::clamp<float>(0.01f, 100000.0f),
        other::attr::tooltip("How far before it a thing is sharp, where it has a defocus angle. What is nearer or farther is spread the more.")),

  field(projection, other::attr::serializable("Projection"), other::attr::enum_of<other::camera_projection>(),
        other::attr::tooltip("Perspective: a thing is drawn smaller the farther it is. Orthographic: it is drawn the same size however far, as on a map or a plan.")),
  field(fov, other::attr::serializable("Field Of View"), other::attr::tooltip("In degrees, from the top of its picture to the bottom. A perspective camera's.")),
  field(size, other::attr::serializable("Size"), other::attr::clamp<float>(0.001f, 100000.0f),
        other::attr::tooltip("Half the height of what an orthographic camera sees, in the world's units.")),

  field(sensitivity, other::attr::serializable("Sensitivity")),
  field(constrain_pitch, other::attr::serializable("Constrain Pitch")))

#endif  // OTHER_RENDERER_RENDERER_CAMERA_HPP