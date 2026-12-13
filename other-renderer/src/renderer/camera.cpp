/**
 * \file renderer/camera.cpp
 **/
#include "renderer/camera.hpp"

#include <algorithm>
#include <cmath>

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include "core/profiler.hpp"
#include "math/constants.hpp"

#include "renderer/gpu_structs.hpp"

#include "glm/fwd.hpp"

namespace other {

  float depth_ahead(const glm::mat4& projection, const float kept) {
    /// the projection's third and fourth rows, undone for the place along the view
    const float across = kept * 2.f - 1.f;
    const float under = across * projection[2][3] - projection[2][2];
    if (under == 0.f) {
      return 0.f;
    }
    return -(projection[3][2] - across * projection[3][3]) / under;
  }

  void camera::set_viewport_size(const glm::vec2& size) {
    image_size = size;
    projection_matrix = projection_for(aspect());
  }

  real_t camera::aspect() const {
    return image_size.y > 0.f ? image_size.x / image_size.y : 1.f;
  }

  glm::mat4 camera::projection_for(const real_t aspect) const {
    if (orthographic()) {
      const real_t half = std::max(size, 1e-4f);
      return glm::ortho(-half * aspect, half * aspect, -half, half, clip.near_plane, clip.far_plane);
    }
    return glm::perspective(glm::radians(fov), aspect, clip.near_plane, clip.far_plane);
  }

  glm::vec3 camera::center() const {
    return position;
  }

  float camera::yaw() const {
    return euler_angles.x;
  }

  float camera::pitch() const {
    return euler_angles.y;
  }

  float camera::roll() const {
    return euler_angles.z;
  }

  glm::vec3 camera::orientation() const {
    return euler_angles;
  }

  glm::vec3 camera::forward() const {
    return basis.k;
  }

  glm::vec3 camera::up() const {
    return basis.j;
  }

  glm::vec3 camera::right() const {
    return basis.i;
  }

  const orthonormal_basis& camera::get_basis() const {
    return basis;
  }

  void camera::look_from(const glm::vec3& pos) {
    look(pos, pos + direction);
  }

  void camera::look_at(const glm::vec3& target) {
    look(position, target);
  }

  void camera::look(const glm::vec3& position, const glm::vec3& target) {
    PROFILE_SECTION("camera::look");
    this->position = position;
    direction = glm::normalize(target - position);

    /// looking along world up degenerates the basis (cross(direction, up) == 0 -> NaN view
    ///   matrix); pick a perpendicular up that keeps +X as screen right
    glm::vec3 up_reference = world_up;
    if (glm::abs(glm::dot(direction, world_up)) > 0.999f) {
      up_reference = glm::vec3(0.f, 0.f, direction.y > 0.f ? 1.f : -1.f);
    }

    basis = orthonormal_basis(direction, up_reference);
    /// the yaw and pitch adjust_look_orientation keeps, read from where it looks: asked for
    ///  the same look again, as each time a camera is made from a document, they stay
    euler_angles.x = glm::degrees(std::atan2(direction.z, direction.x));
    euler_angles.y = glm::degrees(std::asin(glm::clamp(direction.y, -1.f, 1.f)));
  }

  void camera::adjust_look_orientation(real_t yaw_adjust, real_t pitch_adjust) {
    PROFILE_SECTION("camera::adjust_look_orientation");
    euler_angles.x = yaw() + (yaw_adjust * sensitivity);
    euler_angles.y = pitch() - (pitch_adjust * sensitivity);
    if (constrain_pitch) {
      if (pitch() > 89.0f) {
        euler_angles.y = 89.0f;
      }

      if (pitch() < -89.0f) {
        euler_angles.y = -89.0f;
      }
    }

    glm::vec3 new_dir;
    new_dir.x = satisfy_floating_point_tolerance(cos(glm::radians(yaw())) * cos(glm::radians(pitch())));
    new_dir.y = satisfy_floating_point_tolerance(sin(glm::radians(pitch())));
    new_dir.z = satisfy_floating_point_tolerance(sin(glm::radians(yaw())) * cos(glm::radians(pitch())));
    direction = glm::normalize(new_dir);
    basis = orthonormal_basis(direction, world_up);
  }

  void camera::calculate_matrices(const glm::ivec2& window_size) {
    PROFILE_SECTION("camera::calculate_matrices");
    get_view_matrix();
    get_projection_matrix(window_size);
    cam_frustum.set_from_camera(position, direction, up(), fov, aspect(), clip.near_plane, clip.far_plane);
  }

  glm::mat4& camera::get_view_matrix() {
    view_matrix = glm::lookAt(position, position + direction, up());
    return view_matrix;
  }

  glm::mat4& camera::get_projection_matrix(const glm::ivec2& window_size) {
    image_size = glm::vec2(window_size);
    projection_matrix = projection_for(aspect());
    return projection_matrix;
  }

  namespace {

    /// the picture's own axes in the world, as the view matrix has them: the way the
    ///  camera looks, and what is right and up in what it draws
    struct picture_axes {
      glm::vec3 look;
      glm::vec3 across;
      glm::vec3 upward;
    };

    picture_axes axes_of(const glm::vec3& direction, const glm::vec3& up) {
      const glm::vec3 look = glm::normalize(direction);
      const glm::vec3 across = glm::normalize(glm::cross(look, up));
      return { look, across, glm::cross(across, look) };
    }

  }  // namespace

  ray camera::screen_ray(const glm::vec2& point, const glm::vec2& picture) const {
    const picture_axes axes = axes_of(direction, up());
    if (picture.x <= 0.f || picture.y <= 0.f) {
      return ray{ position, axes.look };
    }
    if (orthographic()) {
      /// every point of its picture looks the one way, each from its own place
      const real_t half_width = size * (picture.x / picture.y);
      const real_t x = (2.f * point.x / picture.x - 1.f) * half_width;
      const real_t y = (1.f - 2.f * point.y / picture.y) * size;
      return ray{ position + axes.across * x + axes.upward * y, axes.look };
    }
    const real_t half_height = std::tan(glm::radians(fov) * 0.5f);
    const real_t half_width = half_height * (picture.x / picture.y);
    const real_t x = (2.f * point.x / picture.x - 1.f) * half_width;
    const real_t y = (1.f - 2.f * point.y / picture.y) * half_height;
    return ray{ position, axes.look + axes.across * x + axes.upward * y };
  }

  glm::vec3 camera::world_to_screen(const glm::vec3& point, const glm::vec2& picture) const {
    const picture_axes axes = axes_of(direction, up());
    const glm::vec3 to = point - position;
    const real_t depth = glm::dot(to, axes.look);
    if (picture.x <= 0.f || picture.y <= 0.f) {
      return { 0.f, 0.f, depth };
    }
    if (orthographic()) {
      const real_t half = std::max(size, 1e-4f);
      const real_t x = glm::dot(to, axes.across) / (half * (picture.x / picture.y));
      const real_t y = glm::dot(to, axes.upward) / half;
      return { (x + 1.f) * 0.5f * picture.x, (1.f - y) * 0.5f * picture.y, depth };
    }
    const real_t half_height = std::tan(glm::radians(fov) * 0.5f);
    const real_t half_width = half_height * (picture.x / picture.y);
    /// a point level with the camera is drawn nowhere; it is told beside one just in front
    const real_t along = std::abs(depth) > 1e-6f ? depth : 1e-6f;
    const real_t x = glm::dot(to, axes.across) / (along * half_width);
    const real_t y = glm::dot(to, axes.upward) / (along * half_height);
    return { (x + 1.f) * 0.5f * picture.x, (1.f - y) * 0.5f * picture.y, depth };
  }

  gpu::camera_data camera::to_gpu_data() {
    gpu::camera_data cam_data;
    cam_data.position = glm::vec4(position, 1.f);
    cam_data.forward = glm::vec4(direction, 0.f);
    cam_data.camera_features = glm::vec4(clip.near_plane, clip.far_plane, defocus_angle, 0.f);
    cam_data.view_matrix = get_view_matrix();
    cam_data.projection_matrix = get_projection_matrix(image_size);

    return cam_data;
  }


}  // namespace other