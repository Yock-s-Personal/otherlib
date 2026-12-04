/**
 * \file vm/devices/draw_device.cpp
 **/
#include "vm/devices/draw_device.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "math/matrix.hpp"

#include "scripting/script_draw.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using dd = draw_device;

    float number(const device_call& call, const size_t index) {
      return static_cast<float>(call.decimal(index));
    }
    glm::vec3 vec3_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return { parts[0], parts[1], parts[2] };
    }
    glm::vec4 vec4_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return { parts[0], parts[1], parts[2], parts[3] };
    }
    glm::quat quat_of(const device_call& call, const size_t index) {
      const float* parts = call.arguments[index].components;
      return glm::quat{ parts[3], parts[0], parts[1], parts[2] };
    }

    /// a row draws in the scene: the debug views are the editor's own
    debug_draw scene() {
      return script_draw::sink(script_draw::kScene);
    }

    /// a model that has not loaded yet is no failure: it is drawn when it has
    void tell(device_call& call, const script_draw::drawn result) {
      switch (result) {
        case script_draw::drawn::NO_SCENE: call.fail(VM_NO_ACTIVE_SCENE); break;
        case script_draw::drawn::NO_OBJECT: call.fail(VM_STALE_HANDLE); break;
        case script_draw::drawn::NO_COMPONENT: call.fail(VM_BAD_ARGUMENT); break;
        default: break;
      }
    }

    void line(command_device&, device_call& call) {
      scene().line(vec3_of(call, 0), vec3_of(call, 1), vec4_of(call, 2));
    }

    void triangle(command_device&, device_call& call) {
      scene().triangle(vec3_of(call, 0), vec3_of(call, 1), vec3_of(call, 2), vec4_of(call, 3));
    }

    void point(command_device&, device_call& call) {
      scene().point(vec3_of(call, 0), vec4_of(call, 1));
    }

    /// a direction of no length points nowhere
    void ray(command_device&, device_call& call) {
      const glm::vec3 direction = vec3_of(call, 1);
      if (glm::dot(direction, direction) < 1e-12f) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      scene().ray(vec3_of(call, 0), direction, number(call, 2), vec4_of(call, 3));
    }

    void arrow(command_device&, device_call& call) {
      scene().arrow(vec3_of(call, 0), vec3_of(call, 1), vec4_of(call, 2));
    }

    void box(command_device&, device_call& call) {
      scene().aabb(vec3_of(call, 0), vec3_of(call, 1), vec4_of(call, 2));
    }

    void oriented_box(command_device&, device_call& call) {
      scene().obb(compose_mat4(vec3_of(call, 0), quat_of(call, 1), vec3_of(call, 2)), vec4_of(call, 3));
    }

    void sphere(command_device&, device_call& call) {
      scene().sphere(vec3_of(call, 0), number(call, 1), vec4_of(call, 2));
    }

    void frustum(command_device&, device_call& call) {
      tell(call, script_draw::frustum(call.id(0), vec4_of(call, 1), script_draw::kScene));
    }

    void axes(command_device&, device_call& call) {
      scene().transform(compose_mat4(vec3_of(call, 0), quat_of(call, 1), glm::vec3{ 1.f }), number(call, 2));
    }

    void mesh(command_device&, device_call& call) {
      const glm::mat4 placed = compose_mat4(vec3_of(call, 1), quat_of(call, 2), vec3_of(call, 3));
      tell(call, script_draw::mesh(call.id(0), placed, vec4_of(call, 4), call.boolean(5), script_draw::kScene));
    }

    void grid(command_device&, device_call& call) {
      tell(call, script_draw::grid(call.id(0), script_draw::kScene));
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };

    constexpr value_descriptor kLine[] = { { dk::VEC3, "from" }, { dk::VEC3, "to" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kTriangle[] = { { dk::VEC3, "a" }, { dk::VEC3, "b" }, { dk::VEC3, "c" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kPoint[] = { { dk::VEC3, "position" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kRay[] = { { dk::VEC3, "origin" }, { dk::VEC3, "direction" }, { dk::DECIMAL, "length" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kBox[] = { { dk::VEC3, "min" }, { dk::VEC3, "max" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kOrientedBox[] = { { dk::VEC3, "center" }, { dk::QUAT, "rotation" }, { dk::VEC3, "size" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kSphere[] = { { dk::VEC3, "center" }, { dk::DECIMAL, "radius" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kFrustum[] = { { dk::OBJECT, "camera" }, { dk::VEC4, "color" } };
    constexpr value_descriptor kAxes[] = { { dk::VEC3, "position" }, { dk::QUAT, "rotation" }, { dk::DECIMAL, "length" } };
    constexpr value_descriptor kMesh[] = { { dk::OBJECT, "object" }, { dk::VEC3, "position" }, { dk::QUAT, "rotation" }, { dk::VEC3, "scale" }, { dk::VEC4, "color" }, { dk::BOOLEAN, "wireframe" } };
    constexpr value_descriptor kGrid[] = { { dk::OBJECT, "object" } };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { dd::LINE,         "line",         kLine,        kNothing, &line,         VM_SE_WRITES_HOST },
      { dd::TRIANGLE,     "triangle",     kTriangle,    kNothing, &triangle,     VM_SE_WRITES_HOST },
      { dd::POINT,        "point",        kPoint,       kNothing, &point,        VM_SE_WRITES_HOST },
      { dd::RAY,          "ray",          kRay,         kNothing, &ray,          VM_SE_WRITES_HOST },
      { dd::ARROW,        "arrow",        kLine,        kNothing, &arrow,        VM_SE_WRITES_HOST },
      { dd::BOX,          "box",          kBox,         kNothing, &box,          VM_SE_WRITES_HOST },
      { dd::ORIENTED_BOX, "oriented_box", kOrientedBox, kNothing, &oriented_box, VM_SE_WRITES_HOST },
      { dd::SPHERE,       "sphere",       kSphere,      kNothing, &sphere,       VM_SE_WRITES_HOST },
      { dd::FRUSTUM,      "frustum",      kFrustum,     kNothing, &frustum,      VM_SE_WRITES_HOST },
      { dd::AXES,         "axes",         kAxes,        kNothing, &axes,         VM_SE_WRITES_HOST },
      { dd::MESH,         "mesh",         kMesh,        kNothing, &mesh,         VM_SE_WRITES_HOST },
      { dd::GRID,         "grid",         kGrid,        kNothing, &grid,         VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> draw_device::functions() const {
    return kFunctions;
  }

}  // namespace other
