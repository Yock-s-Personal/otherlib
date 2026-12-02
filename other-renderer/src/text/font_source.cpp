/**
 * \file text/font_source.cpp
 **/
#include "text/font_source.hpp"

#include <filesystem>

#include <xxHash/xxh3.h>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "text/font_maker.hpp"

namespace other {

  filepath baked_font_beside(const filepath& font_file) {
    filepath beside = font_file;
    beside += kBakedFontExtension;
    return beside;
  }

  filepath kept_font_file(const filepath& kept_folder, const filepath& font_file) {
    const std::string where = font_file.lexically_normal().generic_string();
    return kept_folder / std::format("{}-{:016x}{}", font_file.filename().string(), XXH3_64bits(where.data(), where.size()), kBakedFontExtension);
  }

  loaded_font load_font_file(const filepath& file, const filepath& kept_folder) {
    PROFILE_SECTION("load_font_file");
    loaded_font loaded;

    if (file.extension() == kBakedFontExtension) {
      if (opt<font_data> baked = read_baked_font(file); baked.has_value()) {
        loaded.data = std::move(*baked);
        loaded.from = loaded_font::source::BAKED;
      } else {
        loaded.problem = std::format("'{}' is not a baked font this engine reads (it reads version {})", file.string(), kBakedFontFormatVersion);
      }
      return loaded;
    }

    const ostd::vector<uint8_t> bytes = read_font_bytes(file);
    if (bytes.empty()) {
      loaded.problem = std::format("font file '{}' cannot be read", file.string());
      return loaded;
    }
    const font_settings settings = read_font_settings(file, loaded.warnings);
    const uint64_t stamp = font_stamp(bytes, settings);

    /// a baked font of other bytes or other settings is stale, and passed over
    const auto fresh = [stamp](const filepath& baked_file) -> opt<font_data> {
      const opt<uint64_t> baked_stamp = read_baked_font_stamp(baked_file);
      return baked_stamp.has_value() && *baked_stamp == stamp ? read_baked_font(baked_file) : std::nullopt;
    };

    if (opt<font_data> baked = fresh(baked_font_beside(file)); baked.has_value()) {
      loaded.data = std::move(*baked);
      loaded.from = loaded_font::source::BAKED;
      return loaded;
    }
    const filepath kept = kept_folder.empty() ? filepath{} : kept_font_file(kept_folder, file);
    if (!kept.empty()) {
      if (opt<font_data> baked = fresh(kept); baked.has_value()) {
        loaded.data = std::move(*baked);
        loaded.from = loaded_font::source::KEPT;
        return loaded;
      }
    }

    loaded.data = make_font(bytes, settings);
    if (!loaded.data.valid()) {
      loaded.data = {};
      loaded.problem = std::format("'{}' is not a font the engine can make glyphs from, or has none of the characters asked for", file.string());
      return loaded;
    }
    loaded.from = loaded_font::source::MADE;
    if (!kept.empty() && !write_baked_font(loaded.data, kept)) {
      loaded.warnings.push_back(std::format("the font made from '{}' could not be kept as '{}'; it is made again next time", file.string(), kept.string()));
    }
    return loaded;
  }

}  // namespace other
