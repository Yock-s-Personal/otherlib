/**
 * ile services/thumbnail_cache.hpp
 * small pictures of the image files a window shows, made off the main thread and kept in
 * memory. nothing of it is an asset: a folder of large images is looked at without one of
 * them being loaded into the game's textures
 **/
#ifndef OTHER_EDITOR_SERVICES_THUMBNAIL_CACHE_HPP
#define OTHER_EDITOR_SERVICES_THUMBNAIL_CACHE_HPP

#include <functional>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "services/off_frame_cache.hpp"

namespace other {

  /// an image as it is read from a file: four bytes a pixel, the top row first
  struct picture_pixels {
    ostd::vector<uint8_t> rgba = {};
    int32_t width = 0;
    int32_t height = 0;

    bool valid() const { return width > 0 && height > 0 && rgba.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4; }
  };

  class thumbnail_cache {
   public:
    using state = picture_state;
    using pixels = picture_pixels;
    using picture = cached_picture;

    /// the longer side of a picture
    static constexpr int32_t kSide = 128;
    /// pictures kept before the ones not asked for longest are let go
    static constexpr size_t kKept = 256;
    /// pictures handed to the GPU in one frame at most
    static constexpr int32_t kUploadsAFrame = 2;
    /// a picture nobody asked for in this many frames is not made, and may be let go
    static constexpr uint64_t kForgottenAfter = 120;

    /// set by whoever has a renderer: makes a texture of the pixels, gives what the UI
    ///  draws it by and, in out_handle, what release takes. 0 when it could not
    std::function<natural_t(const pixels&, uint64_t& out_handle)> upload = nullptr;
    std::function<void(uint64_t handle)> release = nullptr;
    /// reads an image file whole. called off the main thread
    std::function<pixels(const filepath&)> decode = decode_file;

    thumbnail_cache();
    ~thumbnail_cache();
    thumbnail_cache(const thumbnail_cache&) = delete;
    thumbnail_cache& operator=(const thumbnail_cache&) = delete;

    /// the picture of a file, asked for each frame it is shown. modified is when the file
    ///  was written, as whoever lists it has it: another value is another picture, and the
    ///  one there is stays until the new one is made
    picture get(const filepath& file, int64_t modified) { return cache.get(file, modified); }

    /// once a frame on the main thread: takes what was made
    void tick() { cache.tick(); }

    /// lets every picture go and stops the thread. before the renderer goes
    void clear() { cache.clear(); }

    size_t kept() const { return cache.kept(); }

    /// an image file's pixels. not valid for a file that is no image, or one too large
    static pixels decode_file(const filepath& file);
    /// the same picture with its longer side no longer than side
    static pixels shrink(const pixels& from, int32_t side);

   private:
    off_frame_cache<pixels> cache;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_THUMBNAIL_CACHE_HPP
