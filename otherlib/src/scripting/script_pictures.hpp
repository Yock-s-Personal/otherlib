/**
 * \file scripting/script_pictures.hpp
 *
 * what is drawn, brought back to a script: the game's picture written as an image file,
 * and what the engine holds for a texture a script made (a camera's picture, and how far
 * off each pixel of it is) read into the script's own numbers. it is asked in one frame
 * and comes in a later one, so that no frame waits for the GPU. every script language
 * asks these and nothing of its own
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_PICTURES_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_PICTURES_HPP

#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "gpu_resource/renderer_resource.hpp"

namespace other {

  class camera;
  class job_system;
  class renderer;

  namespace script_pictures {

    enum class read_state : uint8_t {
      WAITING,
      CAME,
      NONE,
    };

    /// asks for the game's picture as this frame draws it, written as a PNG at a path a
    ///  script's file is written by. empty when it is asked; otherwise why it is not
    std::string capture(const std::string_view path);
    /// how many are asked and not yet written
    uint32_t capturing();

    /// asks for what the engine holds as a texture a script made, and with `depth` for
    ///  how far ahead of the camera that draws into it each pixel is. asked again, what
    ///  was on its way is let go. false where nothing is drawn, or for another asset
    bool read_back(natural_t texture_asset, bool depth);
    /// CAME once: four bytes a pixel in `pixels` and, where it was asked, a number a
    ///  pixel in `depth`, both a row after another from the picture's first. NONE where
    ///  nothing is asked of the texture, or the spans are not its size
    read_state take_read(natural_t texture_asset, std::span<uint8_t> pixels, std::span<float> depth);

    /// a camera has just drawn into a texture through a pipeline: what is asked of the
    ///  texture is read from here, while the pipeline still keeps that drawing's depth
    void target_drawn(renderer& draws, const std::string_view pipeline, natural_t texture_asset, const resource_handle& target, camera& from);
    /// the frame's pictures are drawn. `targets` are the textures cameras draw into,
    ///  drawn this frame or not: what is asked of one of those waits for its camera
    void frame_drawn(renderer& draws, job_system& jobs, const resource_handle& game_picture, std::span<const natural_t> targets);
    /// what a play's textures asked is not the next play's. a capture on its way is finished
    void end_play();

  }  // namespace script_pictures
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_PICTURES_HPP
