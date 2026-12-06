/**
 * \file model/model.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_MODEL_HPP
#define OTHER_RENDERER_MODEL_MODEL_HPP

#include "core/defines.hpp"
#include "math/bounding_box.hpp"
#include "serialization/reflection.hpp"

#include "gpu_resource/mesh.hpp"
#include "gpu_resource/renderer_resource.hpp"
#include "model/model_source.hpp"
#include "model/skeleton.hpp"
#include "model/vertex.hpp"

namespace other {

  struct shader;

  struct model {
    std::string name;

    /// held, not borrowed: a source the renderer has let go of (made again, read again,
    ///  unloaded) is there for the model until the model is given another
    ref<model_source> source = nullptr;
    skeleton* skel = nullptr;

    ostd::vector<uint32_t> submesh_indices;

    ostd::vector<glm::mat4> bone_matrices;
    ostd::unordered_map<uint32_t, glm::mat4> local_submesh_transforms;
  };

}  // namespace other

OTHER_REFLECT(
  other::model,
  field(name, other::attr::serializable("Name")),
  field(submesh_indices, other::attr::serializable("Submesh Indices")))

#endif  // OTHER_RENDERER_MODEL_MODEL_HPP