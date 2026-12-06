/**
 * \file model/model_importer.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_MODEL_IMPORTER_HPP
#define OTHER_RENDERER_MODEL_MODEL_IMPORTER_HPP

#include <cstdint>
#include <stack>

#include "core/defines.hpp"

#include "model/model_data.hpp"

namespace other {

  struct model_import_result {
    opt<model_data> data = std::nullopt;
    std::string error;
    ostd::vector<std::string> warnings;
  };

  /// what a model may have and still be imported: 0 for any number. asked of the file
  ///  once it has been read and before anything is made of it, so that one too large is
  ///  an error result and costs no more than the reading
  struct import_limits {
    size_t most_vertices = 0;
    size_t most_faces = 0;
  };

  model_import_result import(const filepath& file_path, const import_limits& limits = {});
  /// a mesh from what a script gave. with no parts it is one submesh; a part that runs
  ///  past the triangles is cut to them, and one left with none is not a submesh
  model_data build(const std::string& name, std::span<const vertex> vertices, std::span<const index> indices, std::span<const mesh_part> parts = {});

  namespace model_importer {

    model_import_result import_assimp(const filepath& file_path, const import_limits& limits = {});
    model_import_result import_omdl(const filepath& file_path);

  }  // namespace model_importer
}  // namespace other

#endif  // OTHER_RENDERER_MODEL_MODEL_IMPORTER_HPP