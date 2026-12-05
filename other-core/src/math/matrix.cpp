/**
 * \file math/matrix.cpp
 *
 * the matrices of transforms, as plain floats. these run for every object that is drawn
 * and every body that moves, each frame, and in a build that is not optimised every glm
 * operator is a call of its own: written out, they cost a fraction of what the same thing
 * said with glm does there, and no more in a build that is
 **/
#include "math/matrix.hpp"

#include <cmath>

#include "core/logger.hpp"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace other {

  namespace {

    /// an axis shorter than this has no direction to be read: the scale along it is 0
    constexpr float kNoLength = 1e-18f;

    /// a = b x c
    inline void cross_into(float* a, const float* b, const float* c) {
      a[0] = b[1] * c[2] - b[2] * c[1];
      a[1] = b[2] * c[0] - b[0] * c[2];
      a[2] = b[0] * c[1] - b[1] * c[0];
    }

    /// a unit vector at right angles to one
    inline void perpendicular_into(float* a, const float* v) {
      /// crossed with whichever of two axes it does not lie along
      const float along_x[3] = { 1.f, 0.f, 0.f };
      const float along_y[3] = { 0.f, 1.f, 0.f };
      cross_into(a, v, std::abs(v[0]) < 0.9f ? along_x : along_y);
      const float inverse = 1.f / std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
      a[0] *= inverse;
      a[1] *= inverse;
      a[2] *= inverse;
    }

    /// the axes that had no length are given the directions the others leave, so that the
    ///  three are a right-handed set whatever was there
    void complete_axes(float* x, float* y, float* z, bool has_x, bool has_y, bool has_z) {
      if (has_y && has_z && !has_x) {
        cross_into(x, y, z);
      } else if (has_x && has_z && !has_y) {
        cross_into(y, z, x);
      } else if (has_x && has_y && !has_z) {
        cross_into(z, x, y);
      } else if (has_x) {
        perpendicular_into(y, x);
        cross_into(z, x, y);
      } else if (has_y) {
        perpendicular_into(z, y);
        cross_into(x, y, z);
      } else if (has_z) {
        perpendicular_into(x, z);
        cross_into(y, z, x);
      } else {
        x[0] = 1.f;
        x[1] = 0.f;
        x[2] = 0.f;
        y[0] = 0.f;
        y[1] = 1.f;
        y[2] = 0.f;
        z[0] = 0.f;
        z[1] = 0.f;
        z[2] = 1.f;
      }
    }

  }  // namespace

  void decompose_mat4(const glm::mat4& mat, glm::vec3& out_translation, glm::quat& out_rotation, glm::vec3& out_scale) {
    PROFILE_SECTION_VERBOSE("decompose_mat4");
    const float* m = glm::value_ptr(mat);

    out_translation.x = 0.f;
    out_translation.y = 0.f;
    out_translation.z = 0.f;
    out_rotation.w = 1.f;
    out_rotation.x = 0.f;
    out_rotation.y = 0.f;
    out_rotation.z = 0.f;
    out_scale.x = 1.f;
    out_scale.y = 1.f;
    out_scale.z = 1.f;
    if (std::abs(m[15]) < 1e-7f) {
      return;
    }
    OTHER_ASSERT(std::abs(m[15] - 1.f) < 1e-5f, "Matrix decomposition requires normalized matrix.");
    OTHER_ASSERT(std::abs(m[3]) < 1e-6f && std::abs(m[7]) < 1e-6f && std::abs(m[11]) < 1e-6f, "Matrix decomposition requires no perspective component.");

    out_translation.x = m[12];
    out_translation.y = m[13];
    out_translation.z = m[14];

    /// the three axes are the matrix's first three columns. an axis's length is the scale
    ///  along it. with the lengths taken out, and with what each leans toward the ones
    ///  before it taken out too, the three are a rotation's. the lean is shear: a turned
    ///  object under a parent stretched along one axis has it, and it is not given back
    float axis[3][3] = {
      { m[0], m[1], m[2] },
      { m[4], m[5], m[6] },
      { m[8], m[9], m[10] },
    };
    float* x = axis[0];
    float* y = axis[1];
    float* z = axis[2];

    float sx = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    const bool has_x = sx > kNoLength;
    if (has_x) {
      const float inverse = 1.f / sx;
      x[0] *= inverse;
      x[1] *= inverse;
      x[2] *= inverse;
      const float lean = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
      y[0] -= x[0] * lean;
      y[1] -= x[1] * lean;
      y[2] -= x[2] * lean;
    }

    const float sy = std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
    const bool has_y = sy > kNoLength;
    if (has_y) {
      const float inverse = 1.f / sy;
      y[0] *= inverse;
      y[1] *= inverse;
      y[2] *= inverse;
    }
    if (has_x) {
      const float lean = x[0] * z[0] + x[1] * z[1] + x[2] * z[2];
      z[0] -= x[0] * lean;
      z[1] -= x[1] * lean;
      z[2] -= x[2] * lean;
    }
    if (has_y) {
      const float lean = y[0] * z[0] + y[1] * z[1] + y[2] * z[2];
      z[0] -= y[0] * lean;
      z[1] -= y[1] * lean;
      z[2] -= y[2] * lean;
    }

    const float sz = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    const bool has_z = sz > kNoLength;
    if (has_z) {
      const float inverse = 1.f / sz;
      z[0] *= inverse;
      z[1] *= inverse;
      z[2] *= inverse;
    }

    if (has_x && has_y && has_z) {
      /// a matrix that mirrors (an odd number of its scales are negative) has axes of the
      ///  other hand, which no rotation has. one axis is turned back, and its scale says
      ///  so: the rotation and the three scales are again what the matrix is made of
      const float hand = x[0] * (y[1] * z[2] - y[2] * z[1]) + x[1] * (y[2] * z[0] - y[0] * z[2]) + x[2] * (y[0] * z[1] - y[1] * z[0]);
      if (hand < 0.f) {
        sx = -sx;
        x[0] = -x[0];
        x[1] = -x[1];
        x[2] = -x[2];
      }
    } else {
      complete_axes(x, y, z, has_x, has_y, has_z);
    }
    out_scale.x = has_x ? sx : 0.f;
    out_scale.y = has_y ? sy : 0.f;
    out_scale.z = has_z ? sz : 0.f;

    /// the rotation as a quaternion, from whichever of its four parts is largest: that
    ///  one is divided by, and near 0 it would lose the others
    const float trace = x[0] + y[1] + z[2];
    if (trace > 0.f) {
      float root = std::sqrt(trace + 1.f);
      out_rotation.w = 0.5f * root;
      root = 0.5f / root;
      out_rotation.x = root * (y[2] - z[1]);
      out_rotation.y = root * (z[0] - x[2]);
      out_rotation.z = root * (x[1] - y[0]);
      return;
    }
    constexpr int kNext[3] = { 1, 2, 0 };
    int i = 0;
    if (y[1] > x[0]) {
      i = 1;
    }
    if (z[2] > axis[i][i]) {
      i = 2;
    }
    const int j = kNext[i];
    const int k = kNext[j];
    float root = std::sqrt(axis[i][i] - axis[j][j] - axis[k][k] + 1.f);
    float q[3] = {};
    q[i] = 0.5f * root;
    root = 0.5f / root;
    q[j] = root * (axis[i][j] + axis[j][i]);
    q[k] = root * (axis[i][k] + axis[k][i]);
    out_rotation.x = q[0];
    out_rotation.y = q[1];
    out_rotation.z = q[2];
    out_rotation.w = root * (axis[j][k] - axis[k][j]);
  }

  glm::mat4 compose_mat4(const glm::vec3& translation, const glm::quat& rotation, const glm::vec3& scale) {
    PROFILE_SECTION_VERBOSE("compose_mat4");
    /// the rotation's matrix as glm::mat3_cast writes it, each column times its scale
    const float x = rotation.x;
    const float y = rotation.y;
    const float z = rotation.z;
    const float w = rotation.w;
    const float xx = x * x;
    const float yy = y * y;
    const float zz = z * z;
    const float xy = x * y;
    const float xz = x * z;
    const float yz = y * z;
    const float wx = w * x;
    const float wy = w * y;
    const float wz = w * z;

    glm::mat4 out;
    float* o = glm::value_ptr(out);
    o[0] = (1.f - 2.f * (yy + zz)) * scale.x;
    o[1] = (2.f * (xy + wz)) * scale.x;
    o[2] = (2.f * (xz - wy)) * scale.x;
    o[3] = 0.f;
    o[4] = (2.f * (xy - wz)) * scale.y;
    o[5] = (1.f - 2.f * (xx + zz)) * scale.y;
    o[6] = (2.f * (yz + wx)) * scale.y;
    o[7] = 0.f;
    o[8] = (2.f * (xz + wy)) * scale.z;
    o[9] = (2.f * (yz - wx)) * scale.z;
    o[10] = (1.f - 2.f * (xx + yy)) * scale.z;
    o[11] = 0.f;
    o[12] = translation.x;
    o[13] = translation.y;
    o[14] = translation.z;
    o[15] = 1.f;
    return out;
  }

  glm::mat4 multiply_affine(const glm::mat4& left, const glm::mat4& right) {
    PROFILE_SECTION_VERBOSE("multiply_affine");
    const float* a = glm::value_ptr(left);
    const float* b = glm::value_ptr(right);
    glm::mat4 out;
    float* o = glm::value_ptr(out);
    o[0] = a[0] * b[0] + a[4] * b[1] + a[8] * b[2];
    o[1] = a[1] * b[0] + a[5] * b[1] + a[9] * b[2];
    o[2] = a[2] * b[0] + a[6] * b[1] + a[10] * b[2];
    o[3] = 0.f;
    o[4] = a[0] * b[4] + a[4] * b[5] + a[8] * b[6];
    o[5] = a[1] * b[4] + a[5] * b[5] + a[9] * b[6];
    o[6] = a[2] * b[4] + a[6] * b[5] + a[10] * b[6];
    o[7] = 0.f;
    o[8] = a[0] * b[8] + a[4] * b[9] + a[8] * b[10];
    o[9] = a[1] * b[8] + a[5] * b[9] + a[9] * b[10];
    o[10] = a[2] * b[8] + a[6] * b[9] + a[10] * b[10];
    o[11] = 0.f;
    o[12] = a[0] * b[12] + a[4] * b[13] + a[8] * b[14] + a[12];
    o[13] = a[1] * b[12] + a[5] * b[13] + a[9] * b[14] + a[13];
    o[14] = a[2] * b[12] + a[6] * b[13] + a[10] * b[14] + a[14];
    o[15] = 1.f;
    return out;
  }

  glm::mat4 inverse_affine(const glm::mat4& mat) {
    PROFILE_SECTION_VERBOSE("inverse_affine");
    const float* m = glm::value_ptr(mat);
    /// the three by three part by its cofactors, and the translation taken back through it
    const float c00 = m[5] * m[10] - m[9] * m[6];
    const float c01 = m[9] * m[2] - m[1] * m[10];
    const float c02 = m[1] * m[6] - m[5] * m[2];
    const float inverse = 1.f / (m[0] * c00 + m[4] * c01 + m[8] * c02);

    glm::mat4 out;
    float* o = glm::value_ptr(out);
    o[0] = c00 * inverse;
    o[1] = c01 * inverse;
    o[2] = c02 * inverse;
    o[3] = 0.f;
    o[4] = (m[8] * m[6] - m[4] * m[10]) * inverse;
    o[5] = (m[0] * m[10] - m[8] * m[2]) * inverse;
    o[6] = (m[4] * m[2] - m[0] * m[6]) * inverse;
    o[7] = 0.f;
    o[8] = (m[4] * m[9] - m[8] * m[5]) * inverse;
    o[9] = (m[8] * m[1] - m[0] * m[9]) * inverse;
    o[10] = (m[0] * m[5] - m[4] * m[1]) * inverse;
    o[11] = 0.f;
    o[12] = -(o[0] * m[12] + o[4] * m[13] + o[8] * m[14]);
    o[13] = -(o[1] * m[12] + o[5] * m[13] + o[9] * m[14]);
    o[14] = -(o[2] * m[12] + o[6] * m[13] + o[10] * m[14]);
    o[15] = 1.f;
    return out;
  }

}  // namespace other
