/**
 * \file scripting/dotnet_bindings/draw_bindings.cpp
 **/
#include "scripting/dotnet_bindings/draw_bindings.hpp"

#include <glm/glm.hpp>

#include "core/defines.hpp"

#include "scripting/script_draw.hpp"

namespace other {
  namespace bindings {

    void native_draw_line(float ax, float ay, float az, float bx, float by, float bz, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.line({ ax, ay, az }, { bx, by, bz }, { r, g, b, a });
    }

    void native_draw_triangle(float ax, float ay, float az, float bx, float by, float bz, float cx, float cy, float cz, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.triangle({ ax, ay, az }, { bx, by, bz }, { cx, cy, cz }, { r, g, b, a });
    }

    void native_draw_point(float px, float py, float pz, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.point({ px, py, pz }, { r, g, b, a });
    }

    void native_draw_ray(float ox, float oy, float oz, float dx, float dy, float dz, float len, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.ray({ ox, oy, oz }, { dx, dy, dz }, len, { r, g, b, a });
    }

    void native_draw_arrow(float ax, float ay, float az, float bx, float by, float bz, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.arrow({ ax, ay, az }, { bx, by, bz }, { r, g, b, a });
    }

    void native_draw_aabb(float min_x, float min_y, float min_z, float max_x, float max_y, float max_z, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.aabb({ min_x, min_y, min_z }, { max_x, max_y, max_z }, { r, g, b, a });
    }

    void native_draw_obb(float m00, float m01, float m02, float m03,
                         float m10, float m11, float m12, float m13,
                         float m20, float m21, float m22, float m23,
                         float m30, float m31, float m32, float m33,
                         float r, float g, float b, float a,
                         uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      glm::mat4 xform{ { m00, m01, m02, m03 },
                       { m10, m11, m12, m13 },
                       { m20, m21, m22, m23 },
                       { m30, m31, m32, m33 } };
      draw.obb(xform, { r, g, b, a });
    }

    void native_draw_sphere(float cx, float cy, float cz, float radius, float r, float g, float b, float a, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      draw.sphere({ cx, cy, cz }, radius, { r, g, b, a });
    }

    void native_draw_frustum(float m00, float m01, float m02, float m03,
                             float m10, float m11, float m12, float m13,
                             float m20, float m21, float m22, float m23,
                             float m30, float m31, float m32, float m33,
                             float r, float g, float b, float a,
                             uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      glm::mat4 inv_view_proj{ { m00, m01, m02, m03 },
                               { m10, m11, m12, m13 },
                               { m20, m21, m22, m23 },
                               { m30, m31, m32, m33 } };
      draw.frustum(inv_view_proj, { r, g, b, a });
    }

    nbool32 native_draw_camera_frustum(uint64_t object_id, float r, float g, float b, float a, uint32_t target) {
      return script_draw::frustum(object_id, { r, g, b, a }, target) == script_draw::drawn::YES ? 1u : 0u;
    }

    void native_draw_transform(float m00, float m01, float m02, float m03,
                               float m10, float m11, float m12, float m13,
                               float m20, float m21, float m22, float m23,
                               float m30, float m31, float m32, float m33,
                               float scale, uint32_t target) {
      debug_draw draw = script_draw::sink(target);
      glm::mat4 xform{ { m00, m01, m02, m03 },
                       { m10, m11, m12, m13 },
                       { m20, m21, m22, m23 },
                       { m30, m31, m32, m33 } };
      draw.transform(xform, scale);
    }

    void native_draw_mesh(uint64_t object_id, float m00, float m01, float m02, float m03,
                          float m10, float m11, float m12, float m13,
                          float m20, float m21, float m22, float m23,
                          float m30, float m31, float m32, float m33,
                          float r, float g, float b, float a,
                          nbool32 wireframe, uint32_t target) {
      const glm::mat4 model{ { m00, m01, m02, m03 },
                             { m10, m11, m12, m13 },
                             { m20, m21, m22, m23 },
                             { m30, m31, m32, m33 } };
      /// nothing renderable yet (no component, or the async model load hasn't landed) draws nothing
      const script_draw::drawn result = script_draw::mesh(object_id, model, { r, g, b, a }, wireframe, target);
      OTHER_ASSERT(result != script_draw::drawn::NO_SCENE, "Draw.Mesh: there is no active scene.");
      OTHER_ASSERT(result != script_draw::drawn::NO_OBJECT, "Draw.Mesh: object {} does not exist in the active scene.", object_id);
    }

    void native_draw_grid(uint64_t object_id, uint32_t target) {
      const script_draw::drawn result = script_draw::grid(object_id, target);
      OTHER_ASSERT(result != script_draw::drawn::NO_SCENE, "Draw.Grid: there is no active scene.");
      OTHER_ASSERT(result != script_draw::drawn::NO_OBJECT, "Draw.Grid: object {} does not exist in the active scene.", object_id);
      OTHER_ASSERT(result != script_draw::drawn::NO_COMPONENT, "Draw.Grid: object {} has no grid component.", object_id);
    }

  }  // namespace bindings
}  // namespace other
