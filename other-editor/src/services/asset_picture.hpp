/**
 * \file services/asset_picture.hpp
 * what a picture of a material or of a model is drawn from, read from its file away from
 * the frame: nothing of it is an asset the engine holds, and nothing of it is on the GPU
 * until the frame its picture is drawn in. the drawing itself is the driver's
 **/
#ifndef OTHER_EDITOR_SERVICES_ASSET_PICTURE_HPP
#define OTHER_EDITOR_SERVICES_ASSET_PICTURE_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"
#include "math/bounding_box.hpp"

#include "gpu_resource/material.hpp"
#include "model/model_data.hpp"

#include "services/thumbnail_cache.hpp"

namespace other {

  struct prepared_picture {
    /// a texture one of the materials carries, made small
    struct image {
      /// which of the materials it is for: 0 for a material's own file
      uint32_t material = 0;
      /// the slot's name, hashed as a material keeps it
      natural_t slot = 0;
      picture_pixels pixels;
    };

    /// the material of a material's file; or a model with the materials it was imported
    ///  with, one for each its submeshes name
    opt<model_data> model = std::nullopt;
    ostd::vector<material> materials = {};
    ostd::vector<image> images = {};

    bool valid() const { return model.has_value() || materials.size() == 1; }
  };

  namespace asset_pictures {

    /// the longer side of a texture a picture is drawn with
    constexpr int32_t kTextureSide = 256;
    /// a model's file larger than this, or with more points or faces than these, has no
    ///  picture: handing one to the GPU would be felt in the frame it is done in. and the
    ///  engine's memory hands out no more than 16 MB in one piece, which is what a model's
    ///  points are asked for in: one much larger than this stops the engine as it is
    ///  imported. so a model is asked its size before anything is made of it
    constexpr uintmax_t kLargestModelFile = 32ull * 1024ull * 1024ull;
    constexpr size_t kMostVertices = 100000;
    constexpr size_t kMostFaces = 300000;
    /// textures read for one picture at most
    constexpr size_t kMostImages = 8;

    /// reads a file as what its ending says it is: a model, or else a material. not
    ///  valid for a file that is neither, or a model too large. safe off the main thread
    prepared_picture prepare(const filepath& file);

    /// how far from the origin the corners of a model's box are put. the camera is set
    ///  for a ball of radius 1; a box's corners are farther out than most of what is in
    ///  it, and this far out they are still inside the picture
    constexpr float kCornerReach = 1.25f;

    /// puts whatever is in a box at the origin, its corners kCornerReach from it: what a
    ///  picture's camera is set for
    glm::mat4 placement(const bounding_box& bounds);

  }  // namespace asset_pictures
}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_ASSET_PICTURE_HPP
