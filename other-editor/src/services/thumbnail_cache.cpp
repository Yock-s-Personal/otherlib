/**
 * \file services/thumbnail_cache.cpp
 **/
#include "services/thumbnail_cache.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>

#include <stb/stb_image.h>

#include "core/profiler.hpp"

namespace other {
  namespace {

    /// an image larger than this on a side is not read for a picture
    constexpr int32_t kLargestSide = 16384;
    /// how often what nobody asks for is looked for
    constexpr uint64_t kForgetEvery = 30;

  }  // namespace

  thumbnail_cache::~thumbnail_cache() {
    clear();
  }

  thumbnail_cache::picture thumbnail_cache::get(const filepath& file, int64_t modified) {
    std::string key = file.generic_string();
    const auto [itr, added] = entries.try_emplace(std::move(key));
    entry& asked = itr->second;
    asked.asked = frame;
    if (added) {
      asked.file = file;
    }
    if (added || asked.modified != modified) {
      asked.modified = modified;
      if (!asked.queued) {
        queue(itr->first, asked);
      }
    }
    return { .made = asked.made, .texture = asked.texture, .width = asked.width, .height = asked.height };
  }

  void thumbnail_cache::queue(const std::string& key, entry& asked) {
    asked.queued = true;
    asked.queued_modified = asked.modified;
    {
      const std::scoped_lock lock{ mutex };
      jobs.push_back({ .key = key, .file = asked.file });
    }
    if (!worker.joinable()) {
      worker = std::jthread{ [this](std::stop_token stop) { work(stop); } };
    }
    wake.notify_one();
  }

  void thumbnail_cache::tick() {
    PROFILE_SECTION_VERBOSE("thumbnail_cache::tick");
    ++frame;
    if (entries.empty()) {
      return;
    }

    {
      const std::scoped_lock lock{ mutex };
      std::ranges::move(done, std::back_inserter(finished));
      done.clear();
    }
    for (int32_t i = 0; i < kUploadsAFrame && !finished.empty(); ++i) {
      take(finished.front());
      finished.pop_front();
    }

    if (frame % kForgetEvery == 0) {
      forget_what_nobody_asks_for();
    }
  }

  void thumbnail_cache::take(result& made) {
    const auto itr = entries.find(made.key);
    if (itr == entries.end()) {
      return;
    }

    entry& kept = itr->second;
    kept.queued = false;
    /// the file was written again while its picture was being made
    if (kept.queued_modified != kept.modified) {
      queue(itr->first, kept);
      return;
    }

    let_go(kept);
    if (made.made.valid() && upload != nullptr) {
      kept.texture = upload(made.made, kept.handle);
    }
    kept.made = kept.texture != 0 ? state::READY : state::FAILED;
    kept.width = kept.texture != 0 ? made.made.width : 0;
    kept.height = kept.texture != 0 ? made.made.height : 0;
  }

  void thumbnail_cache::forget_what_nobody_asks_for() {
    /// a picture that is waiting for a window that no longer shows it is not made
    {
      const std::scoped_lock lock{ mutex };
      std::erase_if(jobs, [this](const job& waiting) -> bool {
        const auto itr = entries.find(waiting.key);
        if (itr != entries.end() && itr->second.asked + kForgottenAfter >= frame) {
          return false;
        }
        if (itr != entries.end()) {
          let_go(itr->second);
          entries.erase(itr);
        }
        return true;
      });
    }

    if (entries.size() <= kKept) {
      return;
    }
    /// the ones not asked for longest go first. one that is being made stays: what is made
    ///  of it has to find it
    std::vector<std::pair<uint64_t, const std::string*>> oldest;
    for (const auto& [key, kept] : entries) {
      if (!kept.queued && kept.asked + kForgottenAfter < frame) {
        oldest.emplace_back(kept.asked, &key);
      }
    }
    std::ranges::sort(oldest);
    const size_t over = entries.size() - kKept;
    for (size_t i = 0; i < oldest.size() && i < over; ++i) {
      const auto itr = entries.find(*oldest[i].second);
      let_go(itr->second);
      entries.erase(itr);
    }
  }

  void thumbnail_cache::let_go(entry& kept) {
    if (kept.handle != 0 && release != nullptr) {
      release(kept.handle);
    }
    kept.handle = 0;
    kept.texture = 0;
  }

  void thumbnail_cache::clear() {
    if (worker.joinable()) {
      worker.request_stop();
      wake.notify_all();
      worker.join();
    }
    {
      const std::scoped_lock lock{ mutex };
      jobs.clear();
      done.clear();
    }
    finished.clear();
    for (auto& [key, kept] : entries) {
      let_go(kept);
    }
    entries.clear();
  }

  void thumbnail_cache::work(std::stop_token stop) {
    while (!stop.stop_requested()) {
      job next;
      {
        std::unique_lock lock{ mutex };
        if (!wake.wait(lock, stop, [this]() -> bool { return !jobs.empty(); })) {
          return;
        }
        next = std::move(jobs.front());
        jobs.pop_front();
      }

      pixels made = decode != nullptr ? shrink(decode(next.file), kSide) : pixels{};
      const std::scoped_lock lock{ mutex };
      done.push_back({ .key = std::move(next.key), .made = std::move(made) });
    }
  }

  thumbnail_cache::pixels thumbnail_cache::decode_file(const filepath& file) {
    /// read through the path itself: the image reader opens a file by a narrow name only
    std::ifstream in{ file, std::ios::binary };
    if (!in.is_open()) {
      return {};
    }
    const std::vector<uint8_t> bytes{ std::istreambuf_iterator<char>{ in }, std::istreambuf_iterator<char>{} };
    if (bytes.empty() || bytes.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
      return {};
    }

    int32_t width = 0;
    int32_t height = 0;
    int32_t channels = 0;
    const int32_t length = static_cast<int32_t>(bytes.size());
    if (stbi_info_from_memory(bytes.data(), length, &width, &height, &channels) == 0 || width <= 0 || height <= 0 || width > kLargestSide || height > kLargestSide) {
      return {};
    }
    stbi_uc* read = stbi_load_from_memory(bytes.data(), length, &width, &height, &channels, STBI_rgb_alpha);
    if (read == nullptr) {
      return {};
    }

    pixels made = { .width = width, .height = height };
    made.rgba.assign(read, read + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    stbi_image_free(read);
    return made;
  }

  thumbnail_cache::pixels thumbnail_cache::shrink(const pixels& from, int32_t side) {
    if (!from.valid() || side <= 0) {
      return {};
    }
    const int32_t longer = std::max(from.width, from.height);
    if (longer <= side) {
      return from;
    }

    pixels made;
    made.width = std::max(1, static_cast<int32_t>(static_cast<int64_t>(from.width) * side / longer));
    made.height = std::max(1, static_cast<int32_t>(static_cast<int64_t>(from.height) * side / longer));
    made.rgba.resize(static_cast<size_t>(made.width) * static_cast<size_t>(made.height) * 4);

    /// each pixel is the mean of the block of the image it stands for
    for (int32_t y = 0; y < made.height; ++y) {
      const int32_t top = static_cast<int32_t>(static_cast<int64_t>(y) * from.height / made.height);
      const int32_t bottom = std::max(top + 1, static_cast<int32_t>(static_cast<int64_t>(y + 1) * from.height / made.height));
      for (int32_t x = 0; x < made.width; ++x) {
        const int32_t left = static_cast<int32_t>(static_cast<int64_t>(x) * from.width / made.width);
        const int32_t right = std::max(left + 1, static_cast<int32_t>(static_cast<int64_t>(x + 1) * from.width / made.width));

        uint32_t sum[4] = { 0, 0, 0, 0 };
        for (int32_t row = top; row < bottom; ++row) {
          const uint8_t* at = from.rgba.data() + (static_cast<size_t>(row) * from.width + left) * 4;
          for (int32_t column = left; column < right; ++column, at += 4) {
            sum[0] += at[0];
            sum[1] += at[1];
            sum[2] += at[2];
            sum[3] += at[3];
          }
        }

        const uint32_t count = static_cast<uint32_t>(bottom - top) * static_cast<uint32_t>(right - left);
        uint8_t* out = made.rgba.data() + (static_cast<size_t>(y) * made.width + x) * 4;
        out[0] = static_cast<uint8_t>(sum[0] / count);
        out[1] = static_cast<uint8_t>(sum[1] / count);
        out[2] = static_cast<uint8_t>(sum[2] / count);
        out[3] = static_cast<uint8_t>(sum[3] / count);
      }
    }
    return made;
  }

}  // namespace other
