/**
 * \file tests/core/transform_matrix_tests.cpp
 *
 * the matrices of transforms: put together and multiplied as glm does it, and taken
 * apart into a place, a rotation that is one, and three scales, whatever the matrix:
 * stretched, mirrored, sheared, or flat along an axis
 **/
#include <chrono>
#include <random>

#include <gtest/gtest.h>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include "math/matrix.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    void expect_near(const glm::mat4& got, const glm::mat4& wanted, const float tolerance = 1e-4f) {
      for (glm::length_t column = 0; column < 4; ++column) {
        for (glm::length_t row = 0; row < 4; ++row) {
          EXPECT_NEAR(got[column][row], wanted[column][row], tolerance) << "column " << column << ", row " << row;
        }
      }
    }

    void expect_near(const glm::vec3& got, const glm::vec3& wanted, const float tolerance = 1e-4f) {
      EXPECT_NEAR(got.x, wanted.x, tolerance);
      EXPECT_NEAR(got.y, wanted.y, tolerance);
      EXPECT_NEAR(got.z, wanted.z, tolerance);
    }

    glm::mat4 glm_trs(const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale) {
      return glm::translate(glm::mat4(1.f), position) * glm::toMat4(rotation) * glm::scale(glm::mat4(1.f), scale);
    }

    /// some transforms, the same every run
    struct transforms {
      std::mt19937 random{ 20261202u };
      std::uniform_real_distribution<float> place{ -50.f, 50.f };
      std::uniform_real_distribution<float> turn{ -1.f, 1.f };
      std::uniform_real_distribution<float> size{ 0.2f, 4.f };

      glm::vec3 position() { return { place(random), place(random), place(random) }; }
      glm::quat rotation() { return glm::normalize(glm::quat{ turn(random), turn(random), turn(random), turn(random) }); }
      glm::vec3 scale() { return { size(random), size(random), size(random) }; }
    };

    struct parts {
      glm::vec3 position = {};
      glm::quat rotation = {};
      glm::vec3 scale = {};
    };

    parts apart(const glm::mat4& matrix) {
      parts p;
      decompose_mat4(matrix, p.position, p.rotation, p.scale);
      return p;
    }

  }  // namespace

  class transform_matrix_tests : public other_test {};

  TEST_F(transform_matrix_tests, a_transform_is_put_together_as_glm_puts_it) {
    transforms some;
    for (int i = 0; i < 200; ++i) {
      const glm::vec3 position = some.position();
      const glm::quat rotation = some.rotation();
      const glm::vec3 scale = some.scale();
      expect_near(compose_mat4(position, rotation, scale), glm_trs(position, rotation, scale));
    }
    expect_near(compose_mat4({ 0.f, 0.f, 0.f }, glm::quat{ 1.f, 0.f, 0.f, 0.f }, { 1.f, 1.f, 1.f }), glm::mat4(1.f), 0.f);
    /// a quaternion of all zeros, which older scenes have, is no turn at all, as it is to glm
    expect_near(compose_mat4({ 1.f, 2.f, 3.f }, glm::quat{ 0.f, 0.f, 0.f, 0.f }, { 2.f, 2.f, 2.f }), glm_trs({ 1.f, 2.f, 3.f }, glm::quat{ 0.f, 0.f, 0.f, 0.f }, { 2.f, 2.f, 2.f }), 0.f);
  }

  TEST_F(transform_matrix_tests, two_transforms_are_multiplied_and_one_is_turned_back_as_glm_does_it) {
    transforms some;
    for (int i = 0; i < 200; ++i) {
      const glm::mat4 a = glm_trs(some.position(), some.rotation(), some.scale());
      const glm::mat4 b = glm_trs(some.position(), some.rotation(), some.scale());
      expect_near(multiply_affine(a, b), a * b, 2e-3f);
      expect_near(inverse_affine(a), glm::inverse(a), 2e-3f);
      expect_near(multiply_affine(a, inverse_affine(a)), glm::mat4(1.f), 2e-3f);
      /// and of a matrix with shear in it, which a product of two of them has
      expect_near(inverse_affine(a * b), glm::inverse(a * b), 5e-3f);
    }
  }

  TEST_F(transform_matrix_tests, what_was_put_together_comes_apart_as_it_went_in) {
    transforms some;
    for (int i = 0; i < 500; ++i) {
      const glm::vec3 position = some.position();
      const glm::quat rotation = some.rotation();
      const glm::vec3 scale = some.scale();
      const parts got = apart(compose_mat4(position, rotation, scale));
      expect_near(got.position, position, 1e-5f);
      expect_near(got.scale, scale, 1e-4f);
      EXPECT_NEAR(std::abs(glm::dot(got.rotation, rotation)), 1.f, 1e-5f);
      EXPECT_NEAR(glm::length(got.rotation), 1.f, 1e-5f);
    }
    /// each way round a half turn, where the quaternion's largest part is each of the four
    for (const glm::quat& rotation : { glm::quat{ 1.f, 0.f, 0.f, 0.f }, glm::quat{ 0.f, 1.f, 0.f, 0.f }, glm::quat{ 0.f, 0.f, 1.f, 0.f }, glm::quat{ 0.f, 0.f, 0.f, 1.f } }) {
      const parts got = apart(compose_mat4({ 1.f, 2.f, 3.f }, rotation, { 1.f, 2.f, 3.f }));
      EXPECT_NEAR(std::abs(glm::dot(got.rotation, rotation)), 1.f, 1e-6f);
      expect_near(got.scale, { 1.f, 2.f, 3.f });
    }
  }

  TEST_F(transform_matrix_tests, a_matrix_that_mirrors_comes_apart_into_a_rotation_and_a_negative_scale) {
    transforms some;
    for (const glm::vec3& signs : { glm::vec3{ -1.f, 1.f, 1.f }, glm::vec3{ 1.f, -1.f, 1.f }, glm::vec3{ 1.f, 1.f, -1.f }, glm::vec3{ -1.f, -1.f, 1.f }, glm::vec3{ -1.f, 1.f, -1.f },
                                    glm::vec3{ 1.f, -1.f, -1.f }, glm::vec3{ -1.f, -1.f, -1.f } }) {
      for (int i = 0; i < 40; ++i) {
        const glm::vec3 position = some.position();
        const glm::vec3 scale = some.scale() * signs;
        const glm::mat4 matrix = compose_mat4(position, some.rotation(), scale);
        const parts got = apart(matrix);

        /// a rotation, whatever the signs; an odd number of them is a negative x scale
        EXPECT_NEAR(glm::length(got.rotation), 1.f, 1e-5f);
        const bool mirrors = signs.x * signs.y * signs.z < 0.f;
        EXPECT_EQ(got.scale.x < 0.f, mirrors);
        EXPECT_GT(got.scale.y, 0.f);
        EXPECT_GT(got.scale.z, 0.f);
        expect_near(glm::abs(got.scale), glm::abs(scale), 1e-4f);
        /// and the three are what the matrix is made of
        expect_near(compose_mat4(got.position, got.rotation, got.scale), matrix, 2e-4f);
      }
    }
  }

  TEST_F(transform_matrix_tests, shear_is_taken_out_and_what_is_left_is_a_rotation) {
    transforms some;
    for (int i = 0; i < 200; ++i) {
      /// a turned object under a parent that is stretched along one axis
      const glm::mat4 parent = compose_mat4(some.position(), some.rotation(), { 1.f, 1.f, 17.f });
      const glm::mat4 child = compose_mat4(some.position(), some.rotation(), some.scale());
      const parts got = apart(multiply_affine(parent, child));
      EXPECT_NEAR(glm::length(got.rotation), 1.f, 1e-5f);
      EXPECT_GT(got.scale.x, 0.f);
      EXPECT_GT(got.scale.y, 0.f);
      EXPECT_GT(got.scale.z, 0.f);
      /// the first axis is kept as it is: the matrix's own, at its own length
      const glm::mat4 world = multiply_affine(parent, child);
      expect_near(glm::vec3(glm::toMat4(got.rotation)[0]) * got.scale.x, glm::vec3(world[0]), 2e-3f);
    }
  }

  TEST_F(transform_matrix_tests, a_scale_of_nothing_gives_nothing_there_and_still_a_rotation) {
    const glm::quat turned = glm::normalize(glm::quat{ 0.7f, 0.2f, -0.4f, 0.5f });
    for (const glm::vec3& scale : { glm::vec3{ 0.f, 2.f, 3.f }, glm::vec3{ 2.f, 0.f, 3.f }, glm::vec3{ 2.f, 3.f, 0.f }, glm::vec3{ 2.f, 0.f, 0.f }, glm::vec3{ 0.f, 2.f, 0.f }, glm::vec3{ 0.f, 0.f, 2.f },
                                    glm::vec3{ 0.f, 0.f, 0.f } }) {
      const parts got = apart(compose_mat4({ 4.f, 5.f, 6.f }, turned, scale));
      expect_near(got.position, { 4.f, 5.f, 6.f });
      expect_near(got.scale, scale);
      EXPECT_NEAR(glm::length(got.rotation), 1.f, 1e-5f) << scale.x << " " << scale.y << " " << scale.z;
      /// where two axes are left, the rotation is the one that went in
      if ((scale.x != 0.f) + (scale.y != 0.f) + (scale.z != 0.f) >= 2) {
        EXPECT_NEAR(std::abs(glm::dot(got.rotation, turned)), 1.f, 1e-5f);
      }
    }
    /// a matrix of all zeros is not a transform, and gives what nothing is
    const parts nothing = apart(glm::mat4(0.f));
    expect_near(nothing.scale, { 1.f, 1.f, 1.f });
    EXPECT_FLOAT_EQ(nothing.rotation.w, 1.f);
  }

  /// how long each takes beside the same thing said with glm. it asserts nothing about
  ///  time, which is the machine's: run it by name to read the numbers
  TEST_F(transform_matrix_tests, DISABLED_how_long_each_takes) {
    transforms some;
    constexpr size_t kCount = 4096;
    constexpr size_t kRounds = 50;
    ostd::vector<glm::vec3> positions(kCount);
    ostd::vector<glm::quat> rotations(kCount);
    ostd::vector<glm::vec3> scales(kCount);
    ostd::vector<glm::mat4> matrices(kCount);
    for (size_t i = 0; i < kCount; ++i) {
      positions[i] = some.position();
      rotations[i] = some.rotation();
      scales[i] = some.scale();
      matrices[i] = compose_mat4(positions[i], rotations[i], scales[i]);
    }
    float kept = 0.f;
    const auto timed = [&](const char* name, const auto& each) {
      const auto began = std::chrono::steady_clock::now();
      for (size_t round = 0; round < kRounds; ++round) {
        for (size_t i = 0; i < kCount; ++i) {
          each(i);
        }
      }
      const double nanoseconds = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - began).count();
      std::cout << "    " << name << ": " << nanoseconds / (kRounds * kCount) << " ns each" << std::endl;
    };
    timed("compose_mat4           ", [&](size_t i) { kept += compose_mat4(positions[i], rotations[i], scales[i])[3][0]; });
    timed("  the same with glm    ", [&](size_t i) { kept += glm_trs(positions[i], rotations[i], scales[i])[3][0]; });
    timed("multiply_affine        ", [&](size_t i) { kept += multiply_affine(matrices[i], matrices[kCount - 1 - i])[3][0]; });
    timed("  the same with glm    ", [&](size_t i) { kept += (matrices[i] * matrices[kCount - 1 - i])[3][0]; });
    timed("inverse_affine         ", [&](size_t i) { kept += inverse_affine(matrices[i])[3][0]; });
    timed("  the same with glm    ", [&](size_t i) { kept += glm::inverse(matrices[i])[3][0]; });
    timed("decompose_mat4         ", [&](size_t i) {
      glm::vec3 position, scale;
      glm::quat rotation;
      decompose_mat4(matrices[i], position, rotation, scale);
      kept += rotation.w;
    });
    EXPECT_TRUE(std::isfinite(kept));
  }

}  // namespace other
