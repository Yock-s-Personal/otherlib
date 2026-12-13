/**
 * \file services/asset_picture.cpp
 **/
#include "services/asset_picture.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#include "core/fnv.hpp"
#include "core/profiler.hpp"
#include "file/path_helpers.hpp"

#include "model/model_importer.hpp"

#include "asset/asset.hpp"

namespace other {
  namespace asset_pictures {
    namespace {

      /// a texture a material names, from where the file that names it is. not valid
      ///  when it is not there or is no image
      picture_pixels small_texture(const filepath& named_in, const std::string_view written) {
        if (written.empty() || written.starts_with("embedded:")) {
          return {};
        }
        std::error_code ec;
        const filepath texture = resolve_relative(std::filesystem::absolute(named_in, ec), written);
        if (ec || !std::filesystem::is_regular_file(texture, ec)) {
          return {};
        }
        return thumbnail_cache::shrink(thumbnail_cache::decode_file(texture), kTextureSide);
      }

      void set(material& mat, const std::string_view name, const material_value& value) {
        const natural_t hash = FNV(name);
        mat.params[hash] = value;
        mat.param_names[hash] = std::string{ name };
      }

      prepared_picture prepare_material(const filepath& file) {
        prepared_picture made;
        material_parse_result read = read_material_file(file);
        if (!read.success()) {
          return made;
        }
        for (const auto& [slot, written] : read.mat->texture_paths) {
          if (made.images.size() >= kMostImages) {
            break;
          }
          if (picture_pixels pixels = small_texture(file, written); pixels.valid()) {
            made.images.push_back({ .material = 0, .slot = slot, .pixels = std::move(pixels) });
          }
        }
        made.materials.push_back(std::move(*read.mat));
        return made;
      }

      prepared_picture prepare_model(const filepath& file) {
        prepared_picture made;
        std::error_code ec;
        const uintmax_t size = std::filesystem::file_size(file, ec);
        if (ec || size > kLargestModelFile) {
          return made;
        }
        model_import_result imported = import(file, { .most_vertices = kMostVertices, .most_faces = kMostFaces, .detail_levels = false });
        if (!imported.data.has_value() || !imported.data->valid()) {
          return made;
        }

        /// the values the model's own materials were imported with, as the engine makes
        ///  materials of them when it loads the model, and the picture each is coloured by
        for (const imported_material& from : imported.data->materials) {
          material& mat = made.materials.emplace_back();
          mat.name = from.name;
          set(mat, "base_color", material_value::from(from.base_color));
          set(mat, "emissive_color", material_value::from(from.emissive_color));
          set(mat, "roughness", material_value::from(from.roughness));
          set(mat, "metalness", material_value::from(from.metalness));
          if (made.images.size() < kMostImages) {
            if (picture_pixels pixels = small_texture(file, from.base_color_texture); pixels.valid()) {
              made.images.push_back({ .material = static_cast<uint32_t>(made.materials.size() - 1), .slot = FNV("base_color"), .pixels = std::move(pixels) });
            }
          }
        }
        /// what the picture's camera is set by. a model that came with no box is given
        ///  the one its points have
        model_data& model = *imported.data;
        if (model.bounds.min.x > model.bounds.max.x || model.bounds.min.y > model.bounds.max.y || model.bounds.min.z > model.bounds.max.z) {
          model.bounds = bounding_box{};
          for (const vertex& point : model.vertices) {
            model.bounds.min = glm::min(model.bounds.min, point.position);
            model.bounds.max = glm::max(model.bounds.max, point.position);
          }
        }
        made.model = std::move(model);
        return made;
      }

    }  // namespace

    prepared_picture prepare(const filepath& file) {
      PROFILE_SECTION("asset_pictures::prepare");
      std::string ending = file.extension().string();
      std::ranges::transform(ending, ending.begin(), [](const unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
      return asset::get_type_from_extension(ending) == asset::MODEL_SOURCE ? prepare_model(file) : prepare_material(file);
    }

    glm::mat4 placement(const bounding_box& bounds) {
      const glm::vec3 size = bounds.max - bounds.min;
      /// a box with nothing in it, or of no size, is left where it is
      if (size.x < 0.f || size.y < 0.f || size.z < 0.f) {
        return glm::mat4(1.f);
      }
      const float radius = glm::length(size) * 0.5f;
      if (radius <= 1e-6f) {
        return glm::mat4(1.f);
      }
      const glm::vec3 middle = (bounds.min + bounds.max) * 0.5f;
      return glm::scale(glm::mat4(1.f), glm::vec3(kCornerReach / radius)) * glm::translate(glm::mat4(1.f), -middle);
    }

  }  // namespace asset_pictures
}  // namespace other
