/**
 * \file tests/editor/asset_picture_tests.cpp
 *
 * what the small pictures of materials and models are drawn from, read from a file with no
 * GPU: a material with its textures made small, a model with the materials it came with,
 * and where a model is put for its picture; and that the cache which makes pictures in two
 * halves finishes one only in a frame that has room for it
 **/
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#include "core/fnv.hpp"

#include "model/model_importer.hpp"

#include "render/pipeline_declarations.hpp"

#include "other_test.hpp"
#include "services/asset_picture.hpp"
#include "services/off_frame_cache.hpp"

namespace other {

  namespace {

    /// one of the tests' own models: the engine's are mostly not in the repository
    constexpr const char* kModel = "tests/resources/models/suzanne3.fbx";

  }  // namespace

  class asset_picture_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      /// a material is a file of declarations
      register_declaration_readers();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-asset-picture-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox / "materials");
      std::filesystem::create_directories(sandbox / "textures");
    }

    void TearDown() override {
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
      other_test::TearDown();
    }

    filepath write_file(const filepath& under, const std::string_view text) const {
      const filepath path = sandbox / under;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file << text;
      return path;
    }

    /// an image of one colour, wider than a picture's textures are kept
    filepath write_bitmap(const filepath& under, int32_t width, int32_t height) const {
      const int32_t row = (width * 3 + 3) & ~3;
      std::vector<uint8_t> bytes(54 + static_cast<size_t>(row) * height, 0);
      const auto put = [&bytes](size_t at, uint32_t value) {
        for (size_t i = 0; i < 4; ++i) {
          bytes[at + i] = static_cast<uint8_t>(value >> (8 * i));
        }
      };
      bytes[0] = 'B';
      bytes[1] = 'M';
      put(2, static_cast<uint32_t>(bytes.size()));
      put(10, 54);
      put(14, 40);
      put(18, static_cast<uint32_t>(width));
      put(22, static_cast<uint32_t>(height));
      bytes[26] = 1;
      bytes[28] = 24;
      put(34, static_cast<uint32_t>(row * height));
      for (size_t i = 54; i < bytes.size(); ++i) {
        bytes[i] = 200;
      }
      const filepath path = sandbox / under;
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
      return path;
    }

    filepath sandbox;
  };

  TEST_F(asset_picture_tests, a_material_is_read_with_its_textures_made_small) {
    write_bitmap("textures/wall.bmp", 600, 300);
    const filepath file = write_file("materials/wall.oass", R"(material wall {
  base_color = [0.5, 0.25, 0.125, 1.0]
  roughness = 0.4
  map base_color "../textures/wall.bmp"
  map normal "../textures/not-there.png"
}
)");

    const prepared_picture made = asset_pictures::prepare(file);
    ASSERT_TRUE(made.valid());
    EXPECT_FALSE(made.model.has_value());
    ASSERT_EQ(made.materials.size(), 1u);
    EXPECT_EQ(made.materials[0].name, "wall");
    EXPECT_FLOAT_EQ(made.materials[0].params.at(FNV("roughness")).data.x, 0.4f);

    /// the texture that is there, no larger than a picture needs; the one that is not
    ///  there is left out, and the picture is made without it
    ASSERT_EQ(made.images.size(), 1u);
    EXPECT_EQ(made.images[0].material, 0u);
    EXPECT_EQ(made.images[0].slot, FNV("base_color"));
    EXPECT_TRUE(made.images[0].pixels.valid());
    EXPECT_EQ(made.images[0].pixels.width, asset_pictures::kTextureSide);
    EXPECT_EQ(made.images[0].pixels.height, asset_pictures::kTextureSide / 2);
  }

  TEST_F(asset_picture_tests, a_file_that_is_no_material_has_no_picture) {
    EXPECT_FALSE(asset_pictures::prepare(write_file("materials/broken.oass", "material broken {")).valid());
    EXPECT_FALSE(asset_pictures::prepare(sandbox / "materials" / "not-there.oass").valid());
    /// nor has a material written as TOML, which is no longer read
    EXPECT_FALSE(asset_pictures::prepare(write_file("materials/old.omat", "name = \"old\"\n\n[params]\nroughness = 0.4\n")).valid());
    EXPECT_FALSE(asset_pictures::prepare(write_file("materials/notes.fbx", "a model by its ending and nothing else")).valid());
  }

  TEST_F(asset_picture_tests, a_model_is_read_whole_with_a_box_round_it) {
    const prepared_picture made = asset_pictures::prepare(kModel);
    ASSERT_TRUE(made.valid());
    ASSERT_TRUE(made.model.has_value());
    EXPECT_FALSE(made.model->vertices.empty());
    EXPECT_FALSE(made.model->submeshes.empty());
    EXPECT_LE(made.model->vertices.size(), asset_pictures::kMostVertices);
    const bounding_box& box = made.model->bounds;
    EXPECT_LT(box.min.x, box.max.x);
    EXPECT_LT(box.min.y, box.max.y);
    EXPECT_LT(box.min.z, box.max.z);
    /// a material for each its submeshes name, with the values it was imported with
    for (const submesh& part : made.model->submeshes) {
      EXPECT_LT(part.material_index, std::max<size_t>(made.materials.size(), 1u));
    }
    for (const material& mat : made.materials) {
      EXPECT_TRUE(mat.params.contains(FNV("base_color")));
      EXPECT_TRUE(mat.params.contains(FNV("roughness")));
    }
  }

  TEST_F(asset_picture_tests, a_model_larger_than_asked_for_is_refused_before_anything_is_made_of_it) {
    /// the model has more than three points and more than one face
    const model_import_result by_points = import(kModel, { .most_vertices = 3 });
    EXPECT_FALSE(by_points.data.has_value());
    EXPECT_NE(by_points.error.find("points"), std::string::npos) << by_points.error;
    const model_import_result by_faces = import(kModel, { .most_faces = 1 });
    EXPECT_FALSE(by_faces.data.has_value());
    /// with room for it, and with nothing asked, it is imported as ever
    EXPECT_TRUE(import(kModel, { .most_vertices = 100000, .most_faces = 300000 }).data.has_value());
    EXPECT_TRUE(import(kModel).data.has_value());
  }

  TEST_F(asset_picture_tests, whatever_is_in_a_box_is_put_at_the_origin_with_its_corners_as_far_out_as_a_picture_has_room_for) {
    const bounding_box box{ glm::vec3{ 10.f, -2.f, 4.f }, glm::vec3{ 14.f, 6.f, 6.f } };
    const glm::mat4 placed = asset_pictures::placement(box);

    const glm::vec3 middle = glm::vec3(placed * glm::vec4(12.f, 2.f, 5.f, 1.f));
    EXPECT_NEAR(glm::length(middle), 0.f, 1e-5f);
    /// every corner is as far out as a picture has room for, and nothing of the box farther
    const float reach = asset_pictures::kCornerReach;
    EXPECT_NEAR(glm::length(glm::vec3(placed * glm::vec4(box.min, 1.f))), reach, 1e-5f);
    EXPECT_NEAR(glm::length(glm::vec3(placed * glm::vec4(box.max, 1.f))), reach, 1e-5f);
    EXPECT_NEAR(glm::length(glm::vec3(placed * glm::vec4(14.f, -2.f, 4.f, 1.f))), reach, 1e-5f);
    /// its shape is kept: a point is as far along each side as it was
    const glm::vec3 along = glm::vec3(placed * glm::vec4(14.f, 2.f, 5.f, 1.f));
    EXPECT_GT(along.x, 0.f);
    EXPECT_NEAR(along.y, 0.f, 1e-5f);

    /// a box with nothing in it, and one that is a point, leave what they hold where it is
    EXPECT_EQ(asset_pictures::placement(bounding_box{}), glm::mat4(1.f));
    EXPECT_EQ(asset_pictures::placement(bounding_box{ glm::vec3{ 3.f }, glm::vec3{ 3.f } }), glm::mat4(1.f));
  }

  TEST_F(asset_picture_tests, a_picture_is_finished_only_in_a_frame_that_has_room_and_one_a_frame) {
    std::vector<uint64_t> released;
    int32_t finished = 0;
    bool room = false;
    /// after what its halves count into: it lets its pictures go as it is destroyed
    off_frame_cache<int32_t> cache;
    cache.finishes_a_frame = 1;
    cache.make = [](const filepath& file) -> int32_t {
      return static_cast<int32_t>(file.string().size());
    };
    cache.may_finish = [&room]() -> bool {
      return room;
    };
    cache.finish = [&finished](int32_t& made) -> finished_picture {
      ++finished;
      return { .texture = static_cast<natural_t>(100 + made), .handle = static_cast<uint64_t>(finished), .width = 128, .height = 128 };
    };
    cache.release = [&released](uint64_t handle) {
      released.push_back(handle);
    };

    /// three are asked for, and made away from the frame; with no room none is finished
    const std::vector<std::string> files = { "a.oass", "bb.oass", "ccc.oass" };
    const auto ask = [&]() {
      for (const std::string& file : files) {
        static_cast<void>(cache.get(file, 1));
      }
    };
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (cache.waiting_to_finish() < files.size() && std::chrono::steady_clock::now() < until) {
      ask();
      cache.tick();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    ASSERT_EQ(cache.waiting_to_finish(), files.size());
    EXPECT_EQ(finished, 0);
    EXPECT_EQ(cache.get("a.oass", 1).made, picture_state::WAITING);

    /// with room, one a frame, in the order they were made
    room = true;
    ask();
    cache.tick();
    EXPECT_EQ(finished, 1);
    EXPECT_EQ(cache.waiting_to_finish(), 2u);
    ask();
    cache.tick();
    EXPECT_EQ(finished, 2);
    /// and none in a frame that has none again
    room = false;
    ask();
    cache.tick();
    EXPECT_EQ(finished, 2);
    room = true;
    ask();
    cache.tick();
    EXPECT_EQ(finished, 3);
    EXPECT_EQ(cache.waiting_to_finish(), 0u);

    const cached_picture first = cache.get("a.oass", 1);
    EXPECT_EQ(first.made, picture_state::READY);
    EXPECT_EQ(first.texture, 106u);
    EXPECT_EQ(first.width, 128);

    /// let go of when the cache is cleared
    cache.clear();
    EXPECT_EQ(released.size(), 3u);
  }

}  // namespace other
