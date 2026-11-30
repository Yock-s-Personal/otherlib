/**
 * \file tests/editor/thumbnail_cache_tests.cpp
 *
 * the small pictures an editor window shows of image files: how one is shrunk, and that it
 * is made away from the frame, handed over by a tick, made again when its file is written
 * again and let go of when nobody wants it. no GPU: what uploads a picture here counts
 **/
#include <chrono>
#include <fstream>
#include <thread>

#include "other_test.hpp"
#include "services/thumbnail_cache.hpp"

namespace other {
  namespace {

    using pixels = thumbnail_cache::pixels;
    using state = thumbnail_cache::state;

    pixels solid(int32_t width, int32_t height, uint8_t red, uint8_t green, uint8_t blue) {
      pixels made = { .width = width, .height = height };
      made.rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
      for (size_t i = 0; i < made.rgba.size(); i += 4) {
        made.rgba[i] = red;
        made.rgba[i + 1] = green;
        made.rgba[i + 2] = blue;
        made.rgba[i + 3] = 255;
      }
      return made;
    }

    /// a cache whose pictures go nowhere: it counts what it is given and what it lets go
    struct counted_cache {
      int32_t uploads = 0;
      std::vector<uint64_t> released;
      /// after what it counts into: it lets its textures go as it is destroyed
      thumbnail_cache cache;

      counted_cache() {
        cache.upload = [this](const pixels&, uint64_t& out_handle) -> natural_t {
          out_handle = static_cast<uint64_t>(++uploads);
          return 100 + static_cast<natural_t>(uploads);
        };
        cache.release = [this](uint64_t handle) {
          released.push_back(handle);
        };
      }

      /// ticks as frames would until the file's picture is in that state, or a while passed
      thumbnail_cache::picture wait_for(const filepath& file, int64_t modified, state wanted) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        thumbnail_cache::picture now = cache.get(file, modified);
        while (now.made != wanted && std::chrono::steady_clock::now() < until) {
          std::this_thread::sleep_for(std::chrono::milliseconds(2));
          cache.tick();
          now = cache.get(file, modified);
        }
        return now;
      }
    };

  }  // namespace

  class thumbnail_cache_tests : public other_test {};

  TEST_F(thumbnail_cache_tests, a_picture_is_shrunk_to_its_longer_side_and_keeps_its_shape) {
    const pixels wide = thumbnail_cache::shrink(solid(400, 200, 10, 20, 30), 128);
    ASSERT_TRUE(wide.valid());
    EXPECT_EQ(wide.width, 128);
    EXPECT_EQ(wide.height, 64);
    EXPECT_EQ(wide.rgba[0], 10);
    EXPECT_EQ(wide.rgba[1], 20);
    EXPECT_EQ(wide.rgba[2], 30);
    EXPECT_EQ(wide.rgba[3], 255);

    const pixels tall = thumbnail_cache::shrink(solid(50, 1000, 1, 2, 3), 128);
    EXPECT_EQ(tall.width, 6);
    EXPECT_EQ(tall.height, 128);
    /// one so thin that it would have no width keeps one pixel of it
    EXPECT_EQ(thumbnail_cache::shrink(solid(2, 4000, 1, 2, 3), 128).width, 1);

    /// one that is small enough is as it was
    const pixels little = thumbnail_cache::shrink(solid(64, 128, 9, 9, 9), 128);
    EXPECT_EQ(little.width, 64);
    EXPECT_EQ(little.height, 128);

    /// each pixel is the mean of the block it stands for: black beside white is grey, and
    ///  the left half stays apart from the right
    pixels halves = solid(8, 2, 0, 0, 0);
    for (int32_t y = 0; y < 2; ++y) {
      for (int32_t x = 4; x < 8; ++x) {
        halves.rgba[(static_cast<size_t>(y) * 8 + x) * 4] = 200;
      }
      halves.rgba[(static_cast<size_t>(y) * 8 + 1) * 4 + 1] = 100;
    }
    const pixels two = thumbnail_cache::shrink(halves, 2);
    ASSERT_EQ(two.width, 2);
    ASSERT_EQ(two.height, 1);
    EXPECT_EQ(two.rgba[0], 0);
    EXPECT_EQ(two.rgba[1], 25);
    EXPECT_EQ(two.rgba[4], 200);
    EXPECT_EQ(two.rgba[5], 0);

    EXPECT_FALSE(thumbnail_cache::shrink(pixels{}, 128).valid());
    EXPECT_FALSE(thumbnail_cache::shrink(solid(4, 4, 0, 0, 0), 0).valid());
  }

  TEST_F(thumbnail_cache_tests, an_image_file_is_read_and_a_file_that_is_no_image_is_not) {
    const filepath folder = std::filesystem::temp_directory_path() / "other-thumbnail-tests";
    std::filesystem::create_directories(folder);

    /// two by two, its bottom row first as the format has it: red and green under blue and white
    const uint8_t bitmap[] = {
      'B',
      'M',
      70,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      54,
      0,
      0,
      0,
      40,
      0,
      0,
      0,
      2,
      0,
      0,
      0,
      2,
      0,
      0,
      0,
      1,
      0,
      24,
      0,
      0,
      0,
      0,
      0,
      16,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      0,
      255,
      0,
      255,
      0,
      0,
      0,
      255,
      0,
      0,
      255,
      255,
      255,
      0,
      0,
    };
    {
      std::ofstream out{ folder / "four.bmp", std::ios::binary };
      out.write(reinterpret_cast<const char*>(bitmap), sizeof(bitmap));
    }
    {
      std::ofstream out{ folder / "notes.png", std::ios::binary };
      out << "not an image, whatever it is called";
    }

    const pixels read = thumbnail_cache::decode_file(folder / "four.bmp");
    ASSERT_TRUE(read.valid());
    EXPECT_EQ(read.width, 2);
    EXPECT_EQ(read.height, 2);
    /// the top row first: blue, then white
    EXPECT_EQ((std::vector<uint8_t>{ read.rgba.begin(), read.rgba.begin() + 8 }), (std::vector<uint8_t>{ 0, 0, 255, 255, 255, 255, 255, 255 }));
    EXPECT_EQ((std::vector<uint8_t>{ read.rgba.begin() + 8, read.rgba.end() }), (std::vector<uint8_t>{ 255, 0, 0, 255, 0, 255, 0, 255 }));

    EXPECT_FALSE(thumbnail_cache::decode_file(folder / "notes.png").valid());
    EXPECT_FALSE(thumbnail_cache::decode_file(folder / "not-there.png").valid());

    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
  }

  TEST_F(thumbnail_cache_tests, a_picture_is_made_away_from_the_frame_and_handed_over_by_a_tick) {
    counted_cache counted;
    std::atomic<int32_t> decoded = 0;
    counted.cache.decode = [&decoded](const filepath&) -> pixels {
      ++decoded;
      return solid(300, 100, 5, 6, 7);
    };

    /// asked for, it is not there yet, and asking is all the frame does
    const thumbnail_cache::picture first = counted.cache.get("wall.png", 1);
    EXPECT_EQ(first.made, state::WAITING);
    EXPECT_EQ(first.texture, 0u);
    EXPECT_EQ(counted.uploads, 0);

    const thumbnail_cache::picture made = counted.wait_for("wall.png", 1, state::READY);
    ASSERT_EQ(made.made, state::READY);
    EXPECT_EQ(made.texture, 101u);
    EXPECT_EQ(made.width, 128);
    EXPECT_EQ(made.height, 42);

    /// asked for again, it is the picture there is: nothing is read or made again
    for (int32_t i = 0; i < 20; ++i) {
      counted.cache.tick();
      EXPECT_EQ(counted.cache.get("wall.png", 1).texture, 101u);
    }
    EXPECT_EQ(decoded.load(), 1);
    EXPECT_EQ(counted.uploads, 1);
    EXPECT_TRUE(counted.released.empty());
  }

  TEST_F(thumbnail_cache_tests, a_file_that_is_no_image_fails_once_and_is_not_read_again) {
    counted_cache counted;
    std::atomic<int32_t> decoded = 0;
    counted.cache.decode = [&decoded](const filepath&) -> pixels {
      ++decoded;
      return {};
    };

    const thumbnail_cache::picture failed = counted.wait_for("broken.png", 1, state::FAILED);
    EXPECT_EQ(failed.made, state::FAILED);
    EXPECT_EQ(failed.texture, 0u);
    for (int32_t i = 0; i < 20; ++i) {
      counted.cache.tick();
      static_cast<void>(counted.cache.get("broken.png", 1));
    }
    EXPECT_EQ(decoded.load(), 1);
    EXPECT_EQ(counted.uploads, 0);
  }

  TEST_F(thumbnail_cache_tests, a_file_written_again_gets_another_picture_and_the_old_one_stays_until_then) {
    counted_cache counted;
    counted.cache.decode = [](const filepath&) -> pixels {
      return solid(64, 64, 1, 1, 1);
    };

    ASSERT_EQ(counted.wait_for("wall.png", 1, state::READY).texture, 101u);

    /// written again: the picture there is stays on the screen while the new one is made
    const thumbnail_cache::picture meanwhile = counted.cache.get("wall.png", 2);
    EXPECT_EQ(meanwhile.made, state::READY);
    EXPECT_EQ(meanwhile.texture, 101u);

    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (counted.cache.get("wall.png", 2).texture != 102u && std::chrono::steady_clock::now() < until) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      counted.cache.tick();
    }
    EXPECT_EQ(counted.cache.get("wall.png", 2).texture, 102u);
    EXPECT_EQ(counted.uploads, 2);
    /// and the old texture was let go
    EXPECT_EQ(counted.released, (std::vector<uint64_t>{ 1 }));
  }

  TEST_F(thumbnail_cache_tests, pictures_nobody_asks_for_are_let_go_once_there_are_too_many) {
    counted_cache counted;
    counted.cache.decode = [](const filepath&) -> pixels {
      return solid(8, 8, 1, 1, 1);
    };

    /// more than are kept, each asked for until it is there
    const size_t made = thumbnail_cache::kKept + 20;
    for (size_t i = 0; i < made; ++i) {
      ASSERT_EQ(counted.wait_for(std::format("many/{}.png", i), 1, state::READY).made, state::READY);
    }
    EXPECT_LE(counted.cache.kept(), made);

    /// then only the last few are asked for, for longer than a picture is remembered
    for (uint64_t frame = 0; frame < thumbnail_cache::kForgottenAfter + 70; ++frame) {
      for (size_t i = made - 10; i < made; ++i) {
        static_cast<void>(counted.cache.get(std::format("many/{}.png", i), 1));
      }
      counted.cache.tick();
    }
    /// the ones not asked for longest went, and no more of them than were too many
    EXPECT_EQ(counted.cache.kept(), thumbnail_cache::kKept);
    EXPECT_EQ(counted.released.size(), 20u);
    /// what was being asked for is among what stayed, and none was made twice
    EXPECT_EQ(counted.cache.get(std::format("many/{}.png", made - 3), 1).made, state::READY);
    EXPECT_EQ(counted.uploads, static_cast<int32_t>(made));
  }

  TEST_F(thumbnail_cache_tests, clearing_lets_every_texture_go_and_the_cache_is_used_again_after) {
    counted_cache counted;
    counted.cache.decode = [](const filepath&) -> pixels {
      return solid(8, 8, 1, 1, 1);
    };
    ASSERT_EQ(counted.wait_for("a.png", 1, state::READY).made, state::READY);
    ASSERT_EQ(counted.wait_for("b.png", 1, state::READY).made, state::READY);

    counted.cache.clear();
    EXPECT_EQ(counted.cache.kept(), 0u);
    EXPECT_EQ(counted.released.size(), 2u);

    EXPECT_EQ(counted.wait_for("a.png", 1, state::READY).made, state::READY);
    EXPECT_EQ(counted.uploads, 3);
  }

}  // namespace other
