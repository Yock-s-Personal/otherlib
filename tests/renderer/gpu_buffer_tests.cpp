/**
 * \file tests/renderer/gpu_buffer_tests.cpp
 *
 * what a buffer holds on the CPU: a mesh's static bytes only until the GPU has them, every
 * other buffer's for as long as it is there, since those are written again
 **/
#include <array>
#include <cstring>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "gpu_resource/gpu_buffer.hpp"
#include "renderer/renderer_backend.hpp"

#include "mock_rendering_api.hpp"
#include "other_test.hpp"

namespace other {

  class gpu_buffer_tests : public other_test {
   public:
    void SetUp() override {
      other_test::SetUp();
      using ::testing::_;
      scope<mock_rendering_api> api = make_scope<mock_rendering_api>();
      EXPECT_CALL(*api, on_initialize(_)).Times(1);
      EXPECT_CALL(*api, shutdown_ui_context()).Times(1);
      EXPECT_CALL(*api, on_shutdown(_)).Times(1);
      EXPECT_CALL(*api, buffer_data(_, _, _, _)).WillRepeatedly([this](const resource_handle&, uint32_t, const void* data, size_t size) {
        ++sends;
        sent.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + (data != nullptr ? size : 0));
      });
      subsystem<renderer_backend>::get()->force_set_backend(std::move(api));
    }

    void TearDown() override {
      subsystem<renderer_backend>::get()->unload_backend();
      subsystem<renderer_backend>::shutdown();
      other_test::TearDown();
    }

   protected:
    static constexpr std::array<float, 6> kPoints = { 0.f, 1.f, 2.f, 3.f, 4.f, 5.f };

    uint32_t sends = 0;
    std::vector<uint8_t> sent;

    static gpu_buffer made(gpu_buffer::buf_type type, gpu_buffer::usage usage) {
      gpu_buffer buffer{ resource_handle{ 7, resource_type::BUFFER } };
      buffer.set_buffer_type(type).set_usage(usage).set_data(kPoints.data(), sizeof(kPoints));
      return buffer;
    }
  };

  TEST_F(gpu_buffer_tests, a_meshs_static_bytes_are_given_up_once_they_are_sent) {
    for (const gpu_buffer::buf_type type : { gpu_buffer::VERTEX_BUFFER, gpu_buffer::INDEX_BUFFER }) {
      sends = 0;
      gpu_buffer buffer = made(type, gpu_buffer::STATIC);
      EXPECT_EQ(buffer.cpu_bytes(), sizeof(kPoints));
      EXPECT_EQ(sends, 0u);

      buffer.finalize_buffer();
      EXPECT_EQ(sends, 1u);
      EXPECT_EQ(sent.size(), sizeof(kPoints));
      EXPECT_EQ(buffer.cpu_bytes(), 0u);

      /// there is nothing newer to send, and what the GPU has is not sent again as nothing
      buffer.finalize_buffer();
      buffer.upload_buffer();
      EXPECT_EQ(sends, 1u);

      /// set whole again it has its bytes until they are sent
      buffer.set_data(kPoints.data(), sizeof(kPoints));
      EXPECT_EQ(buffer.cpu_bytes(), sizeof(kPoints));
      buffer.finalize_buffer();
      EXPECT_EQ(sends, 2u);
      EXPECT_EQ(buffer.cpu_bytes(), 0u);
    }
  }

  TEST_F(gpu_buffer_tests, a_buffer_that_is_written_again_keeps_its_bytes) {
    /// a mesh that is filled each frame, and what the shaders read, whatever its usage
    const std::array<std::pair<gpu_buffer::buf_type, gpu_buffer::usage>, 4> kept = { {
      { gpu_buffer::VERTEX_BUFFER, gpu_buffer::DYNAMIC },
      { gpu_buffer::INDEX_BUFFER, gpu_buffer::STREAM },
      { gpu_buffer::UNIFORM_BUFFER, gpu_buffer::STATIC },
      { gpu_buffer::STORAGE_BUFFER, gpu_buffer::DYNAMIC },
    } };
    for (const auto& [type, usage] : kept) {
      sends = 0;
      gpu_buffer buffer = made(type, usage);
      buffer.finalize_buffer();
      EXPECT_EQ(sends, 1u);
      EXPECT_EQ(buffer.cpu_bytes(), sizeof(kPoints));

      /// a part written into it is sent with the rest, which it still has
      const float changed = 9.f;
      buffer.set_buffer_at(sizeof(float), &changed, sizeof(changed));
      buffer.finalize_buffer();
      EXPECT_EQ(sends, 2u);
      ASSERT_EQ(sent.size(), sizeof(kPoints));
      std::array<float, 6> read = {};
      std::memcpy(read.data(), sent.data(), sent.size());
      EXPECT_EQ(read, (std::array<float, 6>{ 0.f, 9.f, 2.f, 3.f, 4.f, 5.f }));
    }
  }

}  // namespace other
