/**
 * \file renderer/shader_file_watch.cpp
 **/
#include "renderer/shader_file_watch.hpp"

#include <system_error>

#include "core/profiler.hpp"

namespace other {

  ostd::vector<filepath> shader_file_watch::changed(const std::span<const filepath> watched) {
    PROFILE_SECTION("shader_file_watch::changed");
    ostd::vector<filepath> settled;
    /// made anew each look: a file no shader is made of any more is forgotten
    ostd::map<std::string, seen_file> looked;
    for (const filepath& file : watched) {
      std::string key = file.generic_string();
      if (looked.contains(key)) {
        continue;
      }
      const auto before = files.find(key);
      std::error_code ec;
      const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, ec);
      if (ec) {
        /// an editor may take a file away for a moment as it saves it
        if (before != files.end()) {
          looked.emplace(std::move(key), before->second);
        }
        continue;
      }
      if (before == files.end()) {
        looked.emplace(std::move(key), seen_file{ .written = written, .told = written });
        continue;
      }
      seen_file seen = before->second;
      if (seen.written != written) {
        seen.written = written;
      } else if (seen.told != written) {
        seen.told = written;
        settled.push_back(file);
      }
      looked.emplace(std::move(key), seen);
    }
    files = std::move(looked);
    return settled;
  }

}  // namespace other
