/**
 * \file services/off_frame_cache.hpp
 * pictures of files, each made in two halves: what can be done away from the frame is done
 * on a thread of the cache's own, and what needs the main thread is done there, a few a
 * frame at most and only when whoever owns the cache says a frame has room. a picture is
 * asked for each frame it is shown: one nobody asks for is not made, and the ones not asked
 * for longest are let go
 **/
#ifndef OTHER_EDITOR_SERVICES_OFF_FRAME_CACHE_HPP
#define OTHER_EDITOR_SERVICES_OFF_FRAME_CACHE_HPP

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/defines.hpp"

namespace other {

  enum class picture_state : uint8_t {
    WAITING = 0,
    READY,
    /// the file is not something a picture can be made of
    FAILED,
  };

  /// a picture as whoever shows it is handed it
  struct cached_picture {
    picture_state made = picture_state::WAITING;
    /// what the UI draws an image by. 0 until it is ready
    natural_t texture = 0;
    int32_t width = 0;
    int32_t height = 0;
  };

  /// what the main thread's half gives: nothing of it set when no picture could be made
  struct finished_picture {
    natural_t texture = 0;
    /// what release is handed when the picture is let go
    uint64_t handle = 0;
    int32_t width = 0;
    int32_t height = 0;
  };

  /// Made is what the thread's half hands the main thread's half
  template <typename Made>
  class off_frame_cache {
   public:
    /// off the main thread: what a file is made into
    std::function<Made(const filepath&)> make = nullptr;
    /// on the main thread, in tick: the picture of what was made
    std::function<finished_picture(Made&)> finish = nullptr;
    std::function<void(uint64_t handle)> release = nullptr;
    /// asked before each finish: false puts what is left off to a later frame. unset,
    ///  there is always room
    std::function<bool()> may_finish = nullptr;

    /// pictures kept before the ones not asked for longest are let go
    size_t most_kept = 256;
    /// pictures finished in one frame at most
    int32_t finishes_a_frame = 2;
    /// a picture nobody asked for in this many frames is not made, and may be let go
    uint64_t forgotten_after = 120;

    off_frame_cache() = default;
    ~off_frame_cache() { clear(); }
    off_frame_cache(const off_frame_cache&) = delete;
    off_frame_cache& operator=(const off_frame_cache&) = delete;

    /// the picture of a file, asked for each frame it is shown. modified is when the file
    ///  was written, as whoever lists it has it: another value is another picture, and the
    ///  one there is stays until the new one is made
    cached_picture get(const filepath& file, int64_t modified) {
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

    /// once a frame on the main thread: finishes what was made, as far as there is room
    void tick() {
      ++frame;
      if (entries.empty()) {
        return;
      }

      {
        const std::scoped_lock lock{ mutex };
        std::ranges::move(done, std::back_inserter(finished));
        done.clear();
      }
      for (int32_t i = 0; i < finishes_a_frame && !finished.empty(); ++i) {
        if (may_finish && !may_finish()) {
          break;
        }
        take(finished.front());
        finished.pop_front();
      }

      if (frame % kForgetEvery == 0) {
        forget_what_nobody_asks_for();
      }
    }

    /// lets every picture go and stops the thread. before what finish and release use goes
    void clear() {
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
      for (auto& [key, kept_entry] : entries) {
        let_go(kept_entry);
      }
      entries.clear();
    }

    size_t kept() const { return entries.size(); }
    /// made, and waiting for a frame with room
    size_t waiting_to_finish() const { return finished.size(); }

   private:
    /// how often what nobody asks for is looked for
    static constexpr uint64_t kForgetEvery = 30;

    struct entry {
      filepath file;
      int64_t modified = 0;
      /// what the picture being made was asked for with
      int64_t queued_modified = 0;
      bool queued = false;
      picture_state made = picture_state::WAITING;
      natural_t texture = 0;
      uint64_t handle = 0;
      int32_t width = 0;
      int32_t height = 0;
      uint64_t asked = 0;
    };

    struct job {
      std::string key;
      filepath file;
    };

    struct result {
      std::string key;
      Made made;
    };

    void queue(const std::string& key, entry& asked) {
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

    void take(result& made) {
      const auto itr = entries.find(made.key);
      if (itr == entries.end()) {
        return;
      }

      entry& kept_entry = itr->second;
      kept_entry.queued = false;
      /// the file was written again while its picture was being made
      if (kept_entry.queued_modified != kept_entry.modified) {
        queue(itr->first, kept_entry);
        return;
      }

      const finished_picture drawn = finish ? finish(made.made) : finished_picture{};
      /// the one there was is let go once the new one is there to take its place
      let_go(kept_entry);
      kept_entry.texture = drawn.texture;
      kept_entry.handle = drawn.handle;
      kept_entry.made = drawn.texture != 0 ? picture_state::READY : picture_state::FAILED;
      kept_entry.width = drawn.texture != 0 ? drawn.width : 0;
      kept_entry.height = drawn.texture != 0 ? drawn.height : 0;
    }

    void forget_what_nobody_asks_for() {
      /// a picture that is waiting for a window that no longer shows it is not made
      {
        const std::scoped_lock lock{ mutex };
        std::erase_if(jobs, [this](const job& waiting) -> bool {
          const auto itr = entries.find(waiting.key);
          if (itr != entries.end() && itr->second.asked + forgotten_after >= frame) {
            return false;
          }
          if (itr != entries.end()) {
            let_go(itr->second);
            entries.erase(itr);
          }
          return true;
        });
      }

      if (entries.size() <= most_kept) {
        return;
      }
      /// the ones not asked for longest go first. one that is being made stays: what is
      ///  made of it has to find it
      std::vector<std::pair<uint64_t, const std::string*>> oldest;
      for (const auto& [key, kept_entry] : entries) {
        if (!kept_entry.queued && kept_entry.asked + forgotten_after < frame) {
          oldest.emplace_back(kept_entry.asked, &key);
        }
      }
      std::ranges::sort(oldest);
      const size_t over = entries.size() - most_kept;
      for (size_t i = 0; i < oldest.size() && i < over; ++i) {
        const auto itr = entries.find(*oldest[i].second);
        let_go(itr->second);
        entries.erase(itr);
      }
    }

    void let_go(entry& kept_entry) {
      if (kept_entry.handle != 0 && release != nullptr) {
        release(kept_entry.handle);
      }
      kept_entry.handle = 0;
      kept_entry.texture = 0;
    }

    void work(std::stop_token stop) {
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

        Made made = make ? make(next.file) : Made{};
        const std::scoped_lock lock{ mutex };
        done.push_back({ .key = std::move(next.key), .made = std::move(made) });
      }
    }

    /// plain containers: a thread other than the main one works with these
    std::unordered_map<std::string, entry> entries = {};
    std::deque<result> finished = {};
    uint64_t frame = 0;

    std::mutex mutex;
    std::condition_variable_any wake;
    std::deque<job> jobs = {};
    std::vector<result> done = {};
    std::jthread worker;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_OFF_FRAME_CACHE_HPP
