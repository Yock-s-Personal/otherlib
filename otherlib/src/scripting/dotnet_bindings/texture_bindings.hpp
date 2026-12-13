/**
 * \file scripting/dotnet_bindings/texture_bindings.hpp
 * a texture a script makes: its pixels are the script's, given whole or a rectangle at a
 * time, and an image file's pixels read for it to start from
 **/
#ifndef OTHERLIB_SCRIPTING_DOTNET_BINDINGS_TEXTURE_BINDINGS_HPP
#define OTHERLIB_SCRIPTING_DOTNET_BINDINGS_TEXTURE_BINDINGS_HPP

#include "core/defines.hpp"

#include "dotnet/types.hpp"

namespace other {
  namespace bindings {

    /// the path a texture of that name is held under, made or not
    const char* native_texture_path(const char* name);
    /// rgba8 row by row. the asset's id; 0 where nothing is drawn, or the pixels were refused.
    ///  filter: 0 linear, 1 nearest. wrap: 0 repeat, 1 clamp, 2 mirror
    natural_t native_texture_apply(const char* name, int32_t width, int32_t height, const uint8_t* pixels, int32_t filter, int32_t wrap, int32_t mipmaps);
    /// the rectangle's own pixels. false while the texture is not loaded: all of it is applied then
    nbool32 native_texture_apply_rect(natural_t asset_id, int32_t x, int32_t y, int32_t width, int32_t height, const uint8_t* pixels);
    /// reads an image file, by a path read as any asset path is, and keeps its pixels for
    ///  native_texture_take_read. false, with why in the log, when there is no image there
    nbool32 native_texture_read_file(const char* path, int32_t* out_width, int32_t* out_height);
    /// gives the pixels last read and lets them go; nothing is given for another count of bytes
    void native_texture_take_read(uint8_t* out_pixels, int32_t byte_count);
    /// false for an asset that is no texture a script made
    nbool32 native_texture_release(natural_t asset_id);
    /// asks for what the engine holds as the texture, and for how far each of its pixels
    ///  is from the camera that draws into it. false where nothing is drawn
    nbool32 native_texture_read_back(natural_t asset_id, nbool32 depth);
    /// 1 once, with the pixels (and the depth, a float a pixel, where it was asked)
    ///  written; 0 while they are on their way; 2 where nothing is asked or the counts
    ///  are not the texture's
    int32_t native_texture_take_read_back(natural_t asset_id, uint8_t* out_pixels, int32_t byte_count, float* out_depth, int32_t depth_count);

    /// the game's picture of this frame as a PNG at a path a script's file is written
    ///  by, a frame or two later. false, with why in the log, where it is not asked
    nbool32 native_screen_capture(const char* path);
    /// how many are asked and not yet written
    int32_t native_screen_capturing();

  }  // namespace bindings
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_DOTNET_BINDINGS_TEXTURE_BINDINGS_HPP
