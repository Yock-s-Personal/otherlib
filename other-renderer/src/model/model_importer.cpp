/**
 * \file model/model_importer.cpp
 **/
#include "model/model_importer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <set>
#include <string>
#include <string_view>

#include <assimp/GltfMaterial.h>
#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/material.h>
#include <assimp/matrix4x4.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <meshoptimizer.h>

#include "core/fnv.hpp"
#include "core/job_system.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

namespace other {

  namespace {

    /// gates the very chatty assimp scene-metadata dump; flip on when debugging an import
    constexpr bool kDebugAssimpImporting = false;

    struct assimp_import_ctx {
      constexpr static uint32_t kSkipped = 0xFFFFFFFF;

      const aiScene* scene = nullptr;
      ostd::vector<uint32_t> submesh_of_mesh;  // [assimp mesh index] -> model_data submesh index, or kSkipped
      ostd::vector<std::string> warnings;

      void warn(std::string message) {
        CORE_LOG_WARN("{}", message);
        warnings.push_back(std::move(message));
      }
    };

    glm::mat4 mat4_from_ai_mat4(const aiMatrix4x4& matrix) {
      glm::mat4 result;
      // the a,b,c,d in assimp is the row ; the 1,2,3,4 is the column
      result[0][0] = matrix.a1;
      result[1][0] = matrix.a2;
      result[2][0] = matrix.a3;
      result[3][0] = matrix.a4;
      result[0][1] = matrix.b1;
      result[1][1] = matrix.b2;
      result[2][1] = matrix.b3;
      result[3][1] = matrix.b4;
      result[0][2] = matrix.c1;
      result[1][2] = matrix.c2;
      result[2][2] = matrix.c3;
      result[3][2] = matrix.c4;
      result[0][3] = matrix.d1;
      result[1][3] = matrix.d2;
      result[2][3] = matrix.d3;
      result[3][3] = matrix.d4;
      return result;
    }

    void log_scene_metadata(const aiScene* scene) {
      if (scene->mMetaData == nullptr) {
        return;
      }

      std::string dump = "Model Metadata:\n";
      for (unsigned int i = 0; i < scene->mMetaData->mNumProperties; ++i) {
        const aiString& key = scene->mMetaData->mKeys[i];
        const aiMetadataEntry& entry = scene->mMetaData->mValues[i];

        dump += std::format(" - Key: {}\n", key.C_Str());
        switch (entry.mType) {
          case AI_BOOL: dump += std::format("   Value: {}\n", *static_cast<bool*>(entry.mData)); break;
          case AI_INT32: dump += std::format("   Value: {}\n", *static_cast<int32_t*>(entry.mData)); break;
          case AI_UINT64: dump += std::format("   Value: {}\n", *static_cast<uint64_t*>(entry.mData)); break;
          case AI_FLOAT: dump += std::format("   Value: {}\n", *static_cast<float*>(entry.mData)); break;
          case AI_DOUBLE: dump += std::format("   Value: {}\n", *static_cast<double*>(entry.mData)); break;
          case AI_AISTRING: dump += std::format("   Value: {}\n", static_cast<aiString*>(entry.mData)->C_Str()); break;
          case AI_AIVECTOR3D: {
            const aiVector3D* vec = static_cast<aiVector3D*>(entry.mData);
            dump += std::format("   Value: ({}, {}, {})\n", vec->x, vec->y, vec->z);
            break;
          }
          default: dump += "   Value: [unknown type]\n"; break;
        }
      }

      CORE_LOG_DEBUG("{}", dump);
    }

    bool node_contains_mesh(const aiNode* node) {
      if (node == nullptr) {
        return false;
      }

      if (node->mNumMeshes > 0) {
        return true;
      }

      for (uint32_t i = 0; i < node->mNumChildren; ++i) {
        if (node_contains_mesh(node->mChildren[i])) {
          return true;
        }
      }

      return false;
    }

    /// per-vertex weight accumulator; results land in vertex bone_ids/bone_weights,
    ///  the skeleton itself never stores weights
    struct bone_influence {
      constexpr static size_t kMaxInfluences = 4;
      size_t current_count = 0;
      int32_t joint_ids[kMaxInfluences] = { -1, -1, -1, -1 };
      float weights[kMaxInfluences] = { 0.f, 0.f, 0.f, 0.f };

      void add(int32_t joint_id, float weight) {
        if (current_count >= kMaxInfluences) {
          // should never get here - aiProcess_LimitBoneWeights caps influences at 4
          CORE_LOG_WARN("More than {} bone influences on a vertex!", kMaxInfluences);
          return;
        }
        joint_ids[current_count] = joint_id;
        weights[current_count] = weight;
        ++current_count;
      }

      void normalize() {
        double total = 0.0;
        for (size_t i = 0; i < kMaxInfluences; ++i) {
          total += weights[i];
        }
        if (total > 0.0) {
          for (size_t i = 0; i < kMaxInfluences; ++i) {
            weights[i] = static_cast<float>(weights[i] / total);
          }
        }
      }
    };

    struct skeleton_build_ctx {
      ostd::set<std::string> rigged_names;      /// node names any aiBone references
      ostd::vector<bone_influence> influences;  /// index-aligned with model_data::vertices
      bool cap_warned = false;
    };

    bool node_contains_bone(const ostd::set<std::string>& rigged_names, const aiNode* node) {
      OTHER_ASSERT(node != nullptr, "aiNode is null");

      if (rigged_names.contains(node->mName.C_Str())) {
        return true;
      }

      for (uint32_t i = 0; i < node->mNumChildren; ++i) {
        if (node_contains_bone(rigged_names, node->mChildren[i])) {
          return true;
        }
      }

      return false;
    }

    /// -1 when the joint cap is hit; the caller drops the subtree so parent indices stay valid
    int16_t emit_joint(const aiNode* node, int16_t parent_idx, skeleton_build_ctx& bctx, skeleton& skel, assimp_import_ctx& ctx) {
      if (skel.joints.size() >= kMaxBones) {
        if (!bctx.cap_warned) {
          bctx.cap_warned = true;
          ctx.warn(std::format("skeleton exceeds the {}-joint cap - '{}' and every joint after it are dropped", kMaxBones, node->mName.C_Str()));
        }
        return -1;
      }

      aiVector3D ai_scaling;
      aiQuaternion ai_rotation;
      aiVector3D ai_position;
      node->mTransformation.Decompose(ai_scaling, ai_rotation, ai_position);

      const glm::vec3 scale = glm::vec3(ai_scaling.x, ai_scaling.y, ai_scaling.z);
      if (std::abs(scale.x - scale.y) > 0.00001f || std::abs(scale.x - scale.z) > 0.00001f) {
        ctx.warn(std::format("bone '{}' has non-uniform scale ({}, {}, {}) - the animation system does not support this and animations will be incorrect", node->mName.C_Str(), scale.x, scale.y, scale.z));
      }

      const int16_t joint_idx = static_cast<int16_t>(skel.joints.size());
      joint& j = skel.joints.emplace_back();
      j.name = node->mName.C_Str();
      j.name_hash = FNV(j.name);
      j.parent = parent_idx;
      j.bind_position = glm::vec3(ai_position.x, ai_position.y, ai_position.z);
      j.bind_rotation = glm::quat(ai_rotation.w, ai_rotation.x, ai_rotation.y, ai_rotation.z);
      j.bind_scale = scale;
      return joint_idx;
    }

    /// joints land parents-first (a node emits before recursing) - build_palette depends
    ///  on this to complete every chain in one forward pass
    void traverse_bone(const aiNode* node, int16_t parent_idx, skeleton_build_ctx& bctx, skeleton& skel, assimp_import_ctx& ctx) {
      const int16_t joint_idx = emit_joint(node, parent_idx, bctx, skel, ctx);
      if (joint_idx == -1) {
        return;
      }

      for (uint32_t child_idx = 0; child_idx < node->mNumChildren; ++child_idx) {
        aiNode* child_node = node->mChildren[child_idx];
        if (node_contains_bone(bctx.rigged_names, child_node)) {
          traverse_bone(child_node, joint_idx, bctx, skel, ctx);
        }
      }
    }

    /// prefix accumulates transforms of every non-joint ancestor this walk skips;
    ///  recorded as skeleton::root_transform at the first root joint for build_palette
    void traverse_node(const aiNode* node, int16_t parent_idx, const glm::mat4& prefix, skeleton_build_ctx& bctx, skeleton& skel, assimp_import_ctx& ctx) {
      OTHER_ASSERT(node != nullptr, "aiNode is null");

      uint32_t num_bone_children = 0;
      for (uint32_t i = 0; i < node->mNumChildren; ++i) {
        if (node_contains_bone(bctx.rigged_names, node->mChildren[i])) {
          ++num_bone_children;
        }
      }

      const bool is_multi_root_parent = num_bone_children > 1;

      /// a transform-carrying "Armature"-style parent joins the skeleton so clip channels
      ///  targeting it can animate it; identity ones just fold into the prefix
      const bool armature_node = (num_bone_children == 1) && !node->mTransformation.IsIdentity() && !node_contains_mesh(node);
      const bool is_bone = bctx.rigged_names.contains(node->mName.C_Str());

      if (is_bone || is_multi_root_parent || armature_node) {
        if (skel.joints.empty()) {
          skel.root_transform = prefix;  // first root wins; disjoint roots share one prefix
        }
        traverse_bone(node, parent_idx, bctx, skel, ctx);
      } else {
        const glm::mat4 child_prefix = prefix * mat4_from_ai_mat4(node->mTransformation);
        for (uint32_t i = 0; i < node->mNumChildren; ++i) {
          traverse_node(node->mChildren[i], parent_idx, child_prefix, bctx, skel, ctx);
        }
      }
    }

    const aiNode* find_first_rigged_mesh_node(const aiScene* scene, const aiNode* node) {
      for (uint32_t i = 0; i < node->mNumMeshes; ++i) {
        if (scene->mMeshes[node->mMeshes[i]]->mNumBones > 0) {
          return node;
        }
      }
      for (uint32_t i = 0; i < node->mNumChildren; ++i) {
        if (const aiNode* found = find_first_rigged_mesh_node(scene, node->mChildren[i])) {
          return found;
        }
      }
      return nullptr;
    }

    void process_assimp_skeleton(assimp_import_ctx& ctx, skeleton_build_ctx& bctx, model_data& data) {
      PROFILE_SECTION("model_importer::import_assimp--process-skeleton");
      const aiScene* scene = ctx.scene;
      skeleton& skel = data.skel;

      skel.name = data.name;

      for (uint32_t mesh_idx = 0; mesh_idx < scene->mNumMeshes; ++mesh_idx) {
        const aiMesh* mesh = scene->mMeshes[mesh_idx];
        for (uint32_t bone_idx = 0; bone_idx < mesh->mNumBones; ++bone_idx) {
          CORE_LOG_DEBUG(" - Creating joint from mesh bone: {}", mesh->mBones[bone_idx]->mName.C_Str());
          bctx.rigged_names.emplace(mesh->mBones[bone_idx]->mName.C_Str());
        }
      }

      traverse_node(scene->mRootNode, -1, glm::mat4(1.f), bctx, skel, ctx);

      /// aiBone::mOffsetMatrix maps mesh space -> bone space; folding inverse(mesh node global)
      ///  into root_transform restores vertex-buffer space: root_transform*bind_chain*offset == identity
      if (const aiNode* mesh_node = find_first_rigged_mesh_node(scene, scene->mRootNode)) {
        glm::mat4 mesh_global{ 1.f };
        for (const aiNode* n = mesh_node; n != nullptr; n = n->mParent) {
          mesh_global = mat4_from_ai_mat4(n->mTransformation) * mesh_global;
        }
        skel.root_transform = glm::inverse(mesh_global) * skel.root_transform;
      }

      /// animation channels can target nodes that no mesh rigs; they still need joints so the clips can drive them
      for (uint32_t anim_idx = 0; anim_idx < scene->mNumAnimations; ++anim_idx) {
        const aiAnimation* animation = scene->mAnimations[anim_idx];

        for (uint32_t channel_idx = 0; channel_idx < animation->mNumChannels; ++channel_idx) {
          const aiNodeAnim* node_anim = animation->mChannels[channel_idx];

          if (node_anim->mNumPositionKeys == 0 && node_anim->mNumRotationKeys == 0 && node_anim->mNumScalingKeys == 0) {
            continue;
          }

          const std::string channel_name = node_anim->mNodeName.C_Str();
          if (skel.find_joint(FNV(channel_name)) != -1) {
            continue;
          }

          const aiNode* node = scene->mRootNode;
          if (node->mName != node_anim->mNodeName) {
            node = node->FindNode(node_anim->mNodeName.C_Str());
          }
          if (node == nullptr) {
            continue;
          }

          CORE_LOG_DEBUG(" - Creating joint from animation channel: {}", channel_name);
          emit_joint(node, -1, bctx, skel, ctx);
        }
      }
    }

    /// pass 1 - decide accept/skip per assimp mesh; every later pass maps mesh indices through this table
    void map_accepted_meshes(assimp_import_ctx& ctx) {
      PROFILE_SECTION("model_importer::import_assimp--map-accepted-meshes");
      const aiScene* scene = ctx.scene;
      ctx.submesh_of_mesh.resize(scene->mNumMeshes, assimp_import_ctx::kSkipped);

      uint32_t next_submesh = 0;
      for (uint32_t i = 0; i < scene->mNumMeshes; ++i) {
        const aiMesh* mesh = scene->mMeshes[i];
        if (!mesh->HasPositions() || !mesh->HasNormals()) {
          ctx.warn(std::format("mesh[{}] '{}' has no vertex {} - skipping import", i, mesh->mName.C_Str(), !mesh->HasPositions() ? "positions" : "normals"));
          continue;
        }
        ctx.submesh_of_mesh[i] = next_submesh++;
      }
    }

    void process_mesh(const aiMesh* mesh, uint32_t mesh_idx, assimp_import_ctx& ctx, model_data& data) {
      OTHER_ASSERT(mesh != nullptr, "Mesh is null");
      PROFILE_SECTION("model_importer::import_assimp--process-mesh");

      const uint32_t submesh_idx = static_cast<uint32_t>(data.submeshes.size());
      OTHER_ASSERT(ctx.submesh_of_mesh[mesh_idx] == submesh_idx, "Mesh remap table out of sync at mesh {}", mesh_idx);

      submesh& sm = data.submeshes.emplace_back();
      sm.name = mesh->mName.C_Str();
      sm.sub_mesh_id = submesh_idx;
      sm.material_index = mesh->mMaterialIndex;
      sm.base_vertex = static_cast<uint32_t>(data.vertices.size());
      sm.vert_cnt = mesh->mNumVertices;
      sm.base_idx = static_cast<uint32_t>(data.indices.size() * 3);
      sm.local_transform = glm::mat4(1.f);  // overwritten with the owning node's transform during traversal

      CORE_LOG_DEBUG("Processing mesh[{}] '{}' -> submesh[{}]", mesh_idx, sm.name, submesh_idx);

      if (!mesh->HasTextureCoords(0)) {
        ctx.warn(std::format("mesh[{}] '{}' has no texture coordinates - defaulting to (0, 0)", mesh_idx, sm.name));
      }

      bounding_box& bounds = sm.bounds;
      bounds.min = glm::vec3(std::numeric_limits<float>::max());
      bounds.max = glm::vec3(std::numeric_limits<float>::lowest());
      for (uint32_t v = 0; v < mesh->mNumVertices; ++v) {
        vertex& vert = data.vertices.emplace_back();
        vert.position = { mesh->mVertices[v].x, mesh->mVertices[v].y, mesh->mVertices[v].z };
        vert.normal = { mesh->mNormals[v].x, mesh->mNormals[v].y, mesh->mNormals[v].z };

        if (mesh->HasTangentsAndBitangents()) {
          vert.tangent = { mesh->mTangents[v].x, mesh->mTangents[v].y, mesh->mTangents[v].z };
          vert.bitangent = { mesh->mBitangents[v].x, mesh->mBitangents[v].y, mesh->mBitangents[v].z };
        }

        if (mesh->HasTextureCoords(0)) {
          vert.tex_coord = { mesh->mTextureCoords[0][v].x, mesh->mTextureCoords[0][v].y };
        }

        bounds.min = glm::min(bounds.min, vert.position);
        bounds.max = glm::max(bounds.max, vert.position);
      }

      uint32_t accepted_faces = 0;
      for (uint32_t f = 0; f < mesh->mNumFaces; ++f) {
        const aiFace& face = mesh->mFaces[f];
        if (face.mNumIndices != 3) {
          /// triangulation is requested from assimp, so a violating face is bad data, not a code bug
          ctx.warn(std::format("mesh[{}] '{}' face[{}] has {} indices (expected 3) - skipping face", mesh_idx, sm.name, f, face.mNumIndices));
          continue;
        }

        index& idx = data.indices.emplace_back();
        idx = { face.mIndices[0], face.mIndices[1], face.mIndices[2] };
        ++accepted_faces;
      }
      sm.idx_cnt = accepted_faces * 3;
    }

    /// pass 2 - geometry, model bounds ; pass 4 - bone rigging (weights land in accepted-submesh vertex ranges)
    void process_assimp_meshes(assimp_import_ctx& ctx, skeleton_build_ctx& bctx, model_data& data) {
      PROFILE_SECTION("model_importer::import_assimp--process-meshes");
      const aiScene* scene = ctx.scene;

      /// room for what the meshes hold and no more: grown a point at a time a vector ends
      ///  with up to half as much again, and a model keeps that for as long as it is loaded
      size_t points = 0;
      size_t faces = 0;
      for (uint32_t i = 0; i < scene->mNumMeshes; ++i) {
        if (ctx.submesh_of_mesh[i] != assimp_import_ctx::kSkipped) {
          points += scene->mMeshes[i]->mNumVertices;
          faces += scene->mMeshes[i]->mNumFaces;
        }
      }
      data.vertices.reserve(points);
      data.indices.reserve(faces);

      for (uint32_t i = 0; i < scene->mNumMeshes; ++i) {
        if (ctx.submesh_of_mesh[i] == assimp_import_ctx::kSkipped) {
          continue;
        }
        process_mesh(scene->mMeshes[i], i, ctx, data);
      }

      data.bounds = bounding_box::empty;
      for (const submesh& sm : data.submeshes) {
        data.bounds.min = glm::min(data.bounds.min, sm.bounds.min);
        data.bounds.max = glm::max(data.bounds.max, sm.bounds.max);
      }

      bctx.influences.resize(data.vertices.size());
      for (uint32_t m = 0; m < scene->mNumMeshes; ++m) {
        PROFILE_SECTION("model_importer::import_assimp--rig-weights");
        const uint32_t sm_idx = ctx.submesh_of_mesh[m];
        if (sm_idx == assimp_import_ctx::kSkipped) {
          continue;
        }

        const aiMesh* mesh = scene->mMeshes[m];
        submesh& sm = data.submeshes[sm_idx];
        if (mesh->mNumBones == 0) {
          sm.rigged = false;
          continue;
        }

        sm.rigged = true;
        for (uint32_t b = 0; b < mesh->mNumBones; ++b) {
          const aiBone* ai_bone = mesh->mBones[b];

          bool has_nonzero_weights = false;
          for (uint32_t w = 0; w < ai_bone->mNumWeights; ++w) {
            if (ai_bone->mWeights[w].mWeight > 0.000001f) {
              has_nonzero_weights = true;
              break;
            }
          }
          if (!has_nonzero_weights) {
            continue;
          }

          /// -1 when the cap dropped this joint; its weights stay unbound
          const int16_t joint_idx = data.skel.find_joint(FNV(ai_bone->mName.C_Str()));
          if (joint_idx == -1) {
            continue;
          }

          data.skel.joints[joint_idx].inverse_bind = mat4_from_ai_mat4(ai_bone->mOffsetMatrix);
          for (uint32_t w = 0; w < ai_bone->mNumWeights; ++w) {
            const aiVertexWeight& weight = ai_bone->mWeights[w];
            bctx.influences[sm.base_vertex + weight.mVertexId].add(joint_idx, weight.mWeight);
          }
        }
      }
    }

    /// pass 3 - node hierarchy; assimp mesh references map through the remap table
    void traverse_assimp_nodes(const aiNode* node, uint32_t node_idx, assimp_import_ctx& ctx, model_data& data, uint32_t level) {
      OTHER_ASSERT(node != nullptr, "aiNode is null");

      {
        mesh_node& n = data.nodes[node_idx];
        n.name = node->mName.C_Str();
        n.local_transform = mat4_from_ai_mat4(node->mTransformation);
        n.inverse_local_transform = glm::inverse(n.local_transform);
        CORE_LOG_DEBUG("{}Node[{}] name: '{}', num_children: {}, num_meshes: {}", std::string(level * 2, ' '), node_idx, n.name, node->mNumChildren, node->mNumMeshes);

        for (uint32_t i = 0; i < node->mNumMeshes; ++i) {
          const uint32_t sm_idx = ctx.submesh_of_mesh[node->mMeshes[i]];
          if (sm_idx == assimp_import_ctx::kSkipped) {
            continue;
          }

          submesh& sm = data.submeshes[sm_idx];
          sm.node_id = node_idx;
          sm.local_transform = n.local_transform;
          n.sub_meshes.push_back(sm_idx);
        }

        n.children.resize(node->mNumChildren);
      }

      /// n is invalidated by the emplace_back below - re-index data.nodes inside the loop
      for (uint32_t i = 0; i < node->mNumChildren; ++i) {
        data.nodes.emplace_back().parent = node_idx;
        const uint32_t child_idx = static_cast<uint32_t>(data.nodes.size() - 1);
        data.nodes[node_idx].children[i] = child_idx;
        traverse_assimp_nodes(node->mChildren[i], child_idx, ctx, data, level + 1);
      }
    }

    void process_assimp_nodes(assimp_import_ctx& ctx, skeleton_build_ctx& bctx, model_data& data) {
      PROFILE_SECTION("model_importer::import_assimp--process-nodes");

      data.nodes.emplace_back();
      traverse_assimp_nodes(ctx.scene->mRootNode, 0, ctx, data, 0);

      /// joints without mesh rigging drive their node's submeshes as rigid attachments
      ///  (identity inverse_bind, full-weight influence); mesh-rigged joints keep pass-4 offsets
      for (mesh_node& node : data.nodes) {
        const int16_t joint_idx = data.skel.find_joint(FNV(node.name));
        if (joint_idx < 0 || bctx.rigged_names.contains(node.name)) {
          continue;
        }

        for (uint32_t sm_idx : node.sub_meshes) {
          submesh& sm = data.submeshes[sm_idx];
          sm.rigged = true;

          CORE_LOG_DEBUG("Rigging submesh[{}] '{}' to node joint '{}'", sm_idx, sm.name, node.name);
          for (uint32_t v = 0; v < sm.vert_cnt; ++v) {
            bctx.influences[sm.base_vertex + v].add(joint_idx, 1.f);
          }
        }
      }
    }

    std::string texture_path(const aiScene* scene, const aiMaterial* ai_material, std::initializer_list<aiTextureType> candidates) {
      for (aiTextureType type : candidates) {
        if (ai_material->GetTextureCount(type) == 0) {
          continue;
        }

        aiString path;
        if (ai_material->GetTexture(type, 0, &path) != aiReturn_SUCCESS) {
          continue;
        }

        std::string result = path.C_Str();
        if (result.empty()) {
          continue;
        }

        /// a texture the file carries inside it (common in .glb), named by its place
        ///  ('*N') or by the name of the file it was
        if (const auto [inside, at] = scene->GetEmbeddedTextureAndIndex(result.c_str()); inside != nullptr && at >= 0) {
          return std::format("embedded:{}", at);
        }
        if (result.front() == '*') {
          return std::format("embedded:{}", result.substr(1));
        }
        return result;
      }

      return {};
    }

    /// pass 5a - the images the file carries, decoded here so the main thread only uploads them
    void process_assimp_textures(const aiScene* scene, model_data& data) {
      PROFILE_SECTION("model_importer::import_assimp--process-textures");

      data.embedded_textures.resize(scene->mNumTextures);
      for (uint32_t i = 0; i < scene->mNumTextures; ++i) {
        const aiTexture* inside = scene->mTextures[i];
        /// an image file's bytes, mWidth of them
        if (inside->mHeight == 0) {
          const std::span<const uint8_t> bytes{ reinterpret_cast<const uint8_t*>(inside->pcData), inside->mWidth };
          data.embedded_textures[i] = texture_importer::decode_texture_data(bytes, std::format("{} (texture {} inside it)", data.name, i));
          continue;
        }

        /// or its pixels as they are
        texture_importer::texture_data& made = data.embedded_textures[i];
        made.width = static_cast<int32_t>(inside->mWidth);
        made.height = static_cast<int32_t>(inside->mHeight);
        made.source_channels = 4;
        const size_t count = static_cast<size_t>(inside->mWidth) * inside->mHeight;
        made.pixels.resize(count * 4);
        for (size_t at = 0; at < count; ++at) {
          const aiTexel& texel = inside->pcData[at];
          made.pixels[at * 4 + 0] = texel.r;
          made.pixels[at * 4 + 1] = texel.g;
          made.pixels[at * 4 + 2] = texel.b;
          made.pixels[at * 4 + 3] = texel.a;
        }
      }
    }

    /// pass 5 - import-side material handoff; texture paths stay relative to the model file's directory
    void process_assimp_materials(const aiScene* scene, model_data& data) {
      PROFILE_SECTION("model_importer::import_assimp--process-materials");

      data.materials.reserve(scene->mNumMaterials);
      for (uint32_t i = 0; i < scene->mNumMaterials; ++i) {
        const aiMaterial* ai_material = scene->mMaterials[i];
        OTHER_ASSERT(ai_material != nullptr, "Material {} is null", i);

        imported_material& mat = data.materials.emplace_back();

        aiString mat_name;
        if (ai_material->Get(AI_MATKEY_NAME, mat_name) == aiReturn_SUCCESS) {
          mat.name = mat_name.C_Str();
        }

        aiColor4D base_color;
        if (ai_material->Get(AI_MATKEY_BASE_COLOR, base_color) == aiReturn_SUCCESS ||
            ai_material->Get(AI_MATKEY_COLOR_DIFFUSE, base_color) == aiReturn_SUCCESS) {
          mat.base_color = { base_color.r, base_color.g, base_color.b, base_color.a };
        }

        aiColor3D emissive;
        if (ai_material->Get(AI_MATKEY_COLOR_EMISSIVE, emissive) == aiReturn_SUCCESS) {
          mat.emissive_color = { emissive.r, emissive.g, emissive.b };
        }

        if (ai_material->Get(AI_MATKEY_ROUGHNESS_FACTOR, mat.roughness) != aiReturn_SUCCESS) {
          mat.roughness = 1.f;
        }
        if (ai_material->Get(AI_MATKEY_METALLIC_FACTOR, mat.metalness) != aiReturn_SUCCESS &&
            ai_material->Get(AI_MATKEY_REFLECTIVITY, mat.metalness) != aiReturn_SUCCESS) {
          mat.metalness = 0.f;
        }

        mat.base_color_texture = texture_path(scene, ai_material, { aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE });
        mat.normal_texture = texture_path(scene, ai_material, { aiTextureType_NORMALS, aiTextureType_HEIGHT });
        mat.metallic_roughness_texture = texture_path(scene, ai_material, { aiTextureType_METALNESS, aiTextureType_DIFFUSE_ROUGHNESS, aiTextureType_UNKNOWN });
        mat.emissive_texture = texture_path(scene, ai_material, { aiTextureType_EMISSIVE });
        /// glTF's occlusion map is handed over as a lightmap
        mat.occlusion_texture = texture_path(scene, ai_material, { aiTextureType_AMBIENT_OCCLUSION, aiTextureType_LIGHTMAP });

        /// each stays at 1 where the file has no such number
        float said = 1.f;
        if (ai_material->Get(AI_MATKEY_EMISSIVE_INTENSITY, said) == aiReturn_SUCCESS) {
          mat.emissive_strength = said;
        }
        if (ai_material->Get(AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0), said) == aiReturn_SUCCESS) {
          mat.normal_strength = said;
        }
        /// the assimp in the tree keeps it under the texture's own key, and a later one under glTF's
        if (ai_material->Get(_AI_MATKEY_TEXTURE_BASE ".strength", aiTextureType_LIGHTMAP, 0, said) == aiReturn_SUCCESS ||
            ai_material->Get(AI_MATKEY_GLTF_TEXTURE_STRENGTH(aiTextureType_LIGHTMAP, 0), said) == aiReturn_SUCCESS) {
          mat.occlusion_strength = said;
        }

        /// glTF says opaque where its file says nothing, so every glTF material has one of the three
        aiString mode;
        if (ai_material->Get(AI_MATKEY_GLTF_ALPHAMODE, mode) == aiReturn_SUCCESS) {
          const std::string_view word{ mode.C_Str() };
          mat.alpha = word == "MASK" ? alpha_mode::kCutout : word == "BLEND" ? alpha_mode::kBlend :
                                                                               alpha_mode::kOpaque;
        }
        if (ai_material->Get(AI_MATKEY_GLTF_ALPHACUTOFF, said) == aiReturn_SUCCESS) {
          mat.alpha_cutoff = said;
        }
        bool both = false;
        mat.two_sided = ai_material->Get(AI_MATKEY_TWOSIDED, both) == aiReturn_SUCCESS && both;
        int shading = 0;
        mat.unlit = ai_material->Get(AI_MATKEY_SHADING_MODEL, shading) == aiReturn_SUCCESS && shading == aiShadingMode_Unlit;

        CORE_LOG_DEBUG(" - Material[{}] '{}': roughness: {}, metalness: {}, textures: [base: '{}', normal: '{}', metallic-roughness: '{}', emissive: '{}', occlusion: '{}']",
                       i, mat.name, mat.roughness, mat.metalness, mat.base_color_texture, mat.normal_texture, mat.metallic_roughness_texture, mat.emissive_texture,
                       mat.occlusion_texture);
      }
    }

    /// immutable clips, seconds-normalized: ticks_per_second dies here
    void process_assimp_animations(assimp_import_ctx& ctx, model_data& data) {
      PROFILE_SECTION("model_importer::import_assimp--process-animations");
      const aiScene* scene = ctx.scene;

      data.clips.reserve(scene->mNumAnimations);
      for (uint32_t anim_idx = 0; anim_idx < scene->mNumAnimations; ++anim_idx) {
        const aiAnimation* animation = scene->mAnimations[anim_idx];
        /// assimp reports 0 when the source file carries no rate
        const double tps = animation->mTicksPerSecond != 0.0 ? animation->mTicksPerSecond : 25.0;

        animation_clip& clip = data.clips.emplace_back();
        clip.name = animation->mName.C_Str();
        if (clip.name.empty()) {
          clip.name = std::format("clip_{}", anim_idx);
        }
        clip.duration = static_cast<float>(animation->mDuration / tps);

        clip.joint_tracks.reserve(animation->mNumChannels);
        for (uint32_t channel_idx = 0; channel_idx < animation->mNumChannels; ++channel_idx) {
          const aiNodeAnim* channel = animation->mChannels[channel_idx];
          if (channel->mNumPositionKeys == 0 && channel->mNumRotationKeys == 0 && channel->mNumScalingKeys == 0) {
            continue;
          }

          joint_track& track = clip.joint_tracks.emplace_back();
          track.joint_name = channel->mNodeName.C_Str();
          track.joint_name_hash = FNV(track.joint_name);

          track.position_keyframes.reserve(channel->mNumPositionKeys);
          for (uint32_t k = 0; k < channel->mNumPositionKeys; ++k) {
            const aiVectorKey& key = channel->mPositionKeys[k];
            track.position_keyframes.push_back({ static_cast<float>(key.mTime / tps), glm::vec3(key.mValue.x, key.mValue.y, key.mValue.z) });
          }
          track.rotation_keyframes.reserve(channel->mNumRotationKeys);
          for (uint32_t k = 0; k < channel->mNumRotationKeys; ++k) {
            const aiQuatKey& key = channel->mRotationKeys[k];
            track.rotation_keyframes.push_back({ static_cast<float>(key.mTime / tps), glm::quat(key.mValue.w, key.mValue.x, key.mValue.y, key.mValue.z) });
          }
          track.scale_keyframes.reserve(channel->mNumScalingKeys);
          for (uint32_t k = 0; k < channel->mNumScalingKeys; ++k) {
            const aiVectorKey& key = channel->mScalingKeys[k];
            track.scale_keyframes.push_back({ static_cast<float>(key.mTime / tps), glm::vec3(key.mValue.x, key.mValue.y, key.mValue.z) });
          }
        }

        CORE_LOG_DEBUG(" - Clip[{}] '{}': {:.3f}s, {} tracks", anim_idx, clip.name, clip.duration, clip.joint_tracks.size());
      }
    }

  }  // namespace

  model_import_result import(const filepath& file_path, const import_limits& limits) {
    PROFILE_SECTION("model_importer::import");

    /// model files are data: every failure here is an error result, never an assert
    if (!std::filesystem::exists(file_path)) {
      return { .error = std::format("model file does not exist: {}", file_path.string()) };
    }

    const std::string extension = file_path.extension().string();
    if (extension == ".omdl") {
      return model_importer::import_omdl(file_path);
    }
    if (extension == ".fbx" || extension == ".obj" || extension == ".gltf" ||
        extension == ".glb" || extension == ".dae" || extension == ".3ds") {
      return model_importer::import_assimp(file_path, limits);
    }

    return { .error = std::format("unsupported model format '{}'", extension) };
  }

  void make_detail_levels(model_data& data) {
    PROFILE_SECTION("model_importer::make_detail_levels");
    static_assert(sizeof(index) == 3 * sizeof(uint32_t), "a triangle is read as its three corners");
    /// the most a level may be from the one before, as a share of the part's size: past
    ///  this the simplifier stops short, and a level that is not much shorter is not kept
    constexpr float kMostStepError = 0.05f;
    /// a level made across hard edges is lit wrongly at some corners, which the
    ///  simplifier's measure of shape says nothing of: its error counts this many times
    ///  over, so a view takes it only where the part is that much smaller
    constexpr float kCrossedEdgeError = 4.f;

    data.detail_indices.clear();
    const size_t own = data.indices.size() * 3;
    /// what makes two vertices one for the simplifier: where it is, its normal, its place
    ///  in a texture and its joints. not its tangents, which are worked out a corner at a
    ///  time and differ in their last digits
    struct corner_values {
      std::array<uint32_t, 16> words{};
      bool operator==(const corner_values&) const = default;
    };
    struct corner_hash {
      size_t operator()(const corner_values& values) const {
        return std::hash<std::string_view>{}(std::string_view{ reinterpret_cast<const char*>(values.words.data()), sizeof(values.words) });
      }
    };
    /// a part a piece over the workers: a part's levels are made of nothing but the part,
    ///  into a list of its own, and the lists are put end to end after in the parts' order
    ostd::vector<ostd::vector<uint32_t>> made_of(data.submeshes.size());
    parallel_for(data.submeshes.size(), 1, [&](size_t first_part, size_t last_part, uint32_t) -> void {
      ostd::vector<uint32_t> from;
      ostd::vector<uint32_t> made;
      ostd::vector<uint32_t> same;
      ostd::unordered_map<corner_values, uint32_t, corner_hash> first_of;
      for (size_t part = first_part; part < last_part; ++part) {
        submesh& sm = data.submeshes[part];
        ostd::vector<uint32_t>& levels = made_of[part];
        sm.levels = {};
        sm.level_count = 0;
        const bool whole =
          sm.idx_cnt >= kLeastDetailTriangles * 3 && sm.idx_cnt % 3 == 0 && sm.base_idx % 3 == 0 &&
          static_cast<size_t>(sm.base_idx) + sm.idx_cnt <= own &&
          static_cast<size_t>(sm.base_vertex) + sm.vert_cnt <= data.vertices.size();
        if (!whole) {
          continue;
        }
        const uint32_t* const corners = &data.indices[sm.base_idx / 3].v0;
        from.assign(corners, corners + sm.idx_cnt);
        /// a corner that names no vertex of the part is bad data, which the simplifier asserts on
        if (std::ranges::any_of(from, [&sm](uint32_t corner) -> bool { return corner >= sm.vert_cnt; })) {
          continue;
        }

        /// many files give every triangle three vertices of its own, and the simplifier
        ///  takes triangles to meet only where they name the same vertex: corners whose
        ///  vertices are the same name the first of them. the part's own triangles and the
        ///  vertices are left as they are
        first_of.clear();
        same.resize(sm.vert_cnt);
        for (uint32_t v = 0; v < sm.vert_cnt; ++v) {
          const vertex& one = data.vertices[sm.base_vertex + v];
          corner_values values;
          std::memcpy(&values.words[0], &one.position, sizeof(float) * 3);
          std::memcpy(&values.words[3], &one.normal, sizeof(float) * 3);
          std::memcpy(&values.words[6], &one.tex_coord, sizeof(float) * 2);
          std::memcpy(&values.words[8], &one.bone_ids, sizeof(uint32_t) * 4);
          std::memcpy(&values.words[12], &one.bone_weights, sizeof(float) * 4);
          same[v] = first_of.try_emplace(values, v).first->second;
        }
        for (uint32_t& corner : from) {
          corner = same[corner];
        }

        const float* const positions = &data.vertices[sm.base_vertex].position.x;
        float error = 0.f;
        /// set once a level could not be made with every hard edge and seam kept
        uint32_t options = 0;
        while (sm.level_count < kMostDetailLevels && from.size() >= kLeastDetailTriangles * 3) {
          const size_t target = (from.size() / 6) * 3;
          const size_t most = from.size() - from.size() / 4;
          made.resize(from.size());
          float step = 0.f;
          size_t count = meshopt_simplify(made.data(), from.data(), from.size(), positions, sm.vert_cnt, sizeof(vertex), target, kMostStepError, options, &step);
          /// a faceted part is all hard edges, each face with normals of its own, and none
          ///  of it can go while they are kept: tried again with triangles let across them.
          ///  a corner of such a level may be lit by the normal of the face beside it
          if ((count == 0 || count > most) && options == 0) {
            options = meshopt_SimplifyPermissive;
            count = meshopt_simplify(made.data(), from.data(), from.size(), positions, sm.vert_cnt, sizeof(vertex), target, kMostStepError, options, &step);
          }
          /// less than a quarter taken away: a level that saves so little is not worth a
          ///  draw of its own
          if (count == 0 || count > most) {
            break;
          }
          /// each level is made from the one before, so it is at most this far from the part
          error += options != 0 ? step * kCrossedEdgeError : step;
          sm.levels[sm.level_count++] = {
            /// from the start of the part's own list, until the lists are put end to end
            .base_idx = static_cast<uint32_t>(levels.size()),
            .idx_cnt = static_cast<uint32_t>(count),
            .error = error,
          };
          levels.insert(levels.end(), made.begin(), made.begin() + static_cast<ptrdiff_t>(count));
          made.resize(count);
          from.swap(made);
        }
      }
    });

    for (size_t part = 0; part < data.submeshes.size(); ++part) {
      submesh& sm = data.submeshes[part];
      const uint32_t base = static_cast<uint32_t>(own + data.detail_indices.size());
      for (uint32_t level = 0; level < sm.level_count; ++level) {
        sm.levels[level].base_idx += base;
      }
      data.detail_indices.insert(data.detail_indices.end(), made_of[part].begin(), made_of[part].end());
    }
    data.detail_indices.shrink_to_fit();
  }

  model_data build(const std::string& name, std::span<const vertex> vertices, std::span<const index> indices, std::span<const mesh_part> parts) {
    PROFILE_SECTION("model_importer::build--from-vertices");

    model_data data;
    data.name = name;

    if (vertices.empty() || indices.empty()) {
      CORE_LOG_ERROR("Cannot build model '{}' from empty geometry", name);
      return data;
    }

    data.vertices = { vertices.begin(), vertices.end() };
    data.indices = { indices.begin(), indices.end() };

    data.bounds = bounding_box::empty;
    for (const vertex& v : vertices) {
      data.bounds.min = glm::min(data.bounds.min, v.position);
      data.bounds.max = glm::max(data.bounds.max, v.position);
    }

    mesh_node& node = data.nodes.emplace_back();
    node.name = name;
    node.local_transform = glm::mat4(1.f);
    node.inverse_local_transform = glm::mat4(1.f);

    /// every submesh has all the vertices under it: its indices are the mesh's own
    const auto add_submesh = [&](uint32_t first_triangle, uint32_t triangle_count, natural_t material_asset) -> void {
      const uint32_t at = static_cast<uint32_t>(data.submeshes.size());
      submesh& sm = data.submeshes.emplace_back();
      sm.base_vertex = 0;
      sm.base_idx = first_triangle * 3;
      sm.vert_cnt = static_cast<uint32_t>(vertices.size());
      sm.idx_cnt = triangle_count * 3;
      sm.material_index = at;
      sm.sub_mesh_id = at;
      sm.node_id = 0;
      sm.local_transform = glm::mat4(1.f);
      sm.name = parts.empty() ? name : std::format("{}_{}", name, at);

      /// of the corners its triangles name: one that names a vertex the mesh has not
      ///  leaves it with no box, and what picks by the box then asks the triangles
      bounding_box box = bounding_box::empty;
      bool whole = true;
      for (const index& triangle : indices.subspan(first_triangle, triangle_count)) {
        for (const uint32_t corner : { triangle.v0, triangle.v1, triangle.v2 }) {
          if (corner >= vertices.size()) {
            whole = false;
            continue;
          }
          box.min = glm::min(box.min, vertices[corner].position);
          box.max = glm::max(box.max, vertices[corner].position);
        }
      }
      if (whole) {
        sm.bounds = box;
      }

      node.sub_meshes.push_back(at);
      data.submesh_material_assets.push_back(material_asset);
    };

    const uint32_t triangles = static_cast<uint32_t>(indices.size());
    for (const mesh_part& part : parts) {
      if (part.first_triangle >= triangles) {
        continue;
      }
      const uint32_t count = std::min(part.triangle_count, triangles - part.first_triangle);
      if (count > 0) {
        add_submesh(part.first_triangle, count, part.material_asset);
      }
    }
    if (data.submeshes.empty()) {
      add_submesh(0, triangles, 0);
    }
    /// no part has a material: as a mesh with none
    if (std::ranges::all_of(data.submesh_material_assets, [](natural_t asset) -> bool { return asset == 0; })) {
      data.submesh_material_assets.clear();
    }

    return data;
  }

  namespace model_importer {

    model_import_result import_assimp(const filepath& file_path, const import_limits& limits) {
      PROFILE_SECTION("model_importer::import_assimp");

      const uint32_t flags =
        aiProcess_CalcTangentSpace         // create binormals/tangents just in case
        | aiProcess_Triangulate            // make sure we're triangles
        | aiProcess_SortByPType            // split meshes by primitive type
        | aiProcess_GenNormals             // make sure we have legit normals
        | aiProcess_GenUVCoords            // convert UVs if required
        | aiProcess_OptimizeMeshes         // batch draws where possible
        | aiProcess_LimitBoneWeights       // if more than N (=4) bone weights, discard least influencing bones and renormalise sum to 1
        | aiProcess_ValidateDataStructure  // validation
        | aiProcess_GlobalScale            // e.g. convert cm to m for fbx import (and other formats where cm is native)
        /// assimp hands every format's texture coordinates with v 0 at an image's last row.
        ///  a texture's first row is at v 0 here, as the game's UI and a script's mesh have it
        | aiProcess_FlipUVs;

      Assimp::Importer importer;
      importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);

      const aiScene* scene = nullptr;
      {
        PROFILE_SECTION("model_importer::import_assimp--read-file");
        scene = importer.ReadFile(file_path.string(), flags);
      }

      if (scene == nullptr) {
        return { .error = std::format("failed to import '{}' [{}]", file_path.string(), importer.GetErrorString()) };
      }

      if constexpr (kDebugAssimpImporting) {
        log_scene_metadata(scene);
      }

      if ((scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0 || scene->mRootNode == nullptr) {
        return { .error = std::format("incomplete scene in '{}' [{}]", file_path.string(), importer.GetErrorString()) };
      }

      if (limits.most_vertices != 0 || limits.most_faces != 0) {
        size_t vertices = 0;
        size_t faces = 0;
        for (uint32_t i = 0; i < scene->mNumMeshes; ++i) {
          vertices += scene->mMeshes[i]->mNumVertices;
          faces += scene->mMeshes[i]->mNumFaces;
        }
        if ((limits.most_vertices != 0 && vertices > limits.most_vertices) || (limits.most_faces != 0 && faces > limits.most_faces)) {
          return { .error = std::format("'{}' has {} points and {} faces, which is more than it was to be imported with", file_path.string(), vertices, faces) };
        }
      }

      CORE_LOG_DEBUG("Model loaded: {} ({} meshes, {} materials, {} textures, {} animations)", file_path.string(),
                     scene->mNumMeshes, scene->mNumMaterials, scene->mNumTextures, scene->mNumAnimations);

      assimp_import_ctx ctx{ .scene = scene };
      skeleton_build_ctx bctx;

      model_data data;
      data.name = file_path.filename().stem().string();

      process_assimp_skeleton(ctx, bctx, data);
      map_accepted_meshes(ctx);
      process_assimp_meshes(ctx, bctx, data);
      process_assimp_nodes(ctx, bctx, data);
      process_assimp_textures(scene, data);
      process_assimp_materials(scene, data);
      process_assimp_animations(ctx, data);

      {
        PROFILE_SECTION("model_importer::import_assimp--apply-influences");
        for (bone_influence& infl : bctx.influences) {
          infl.normalize();
        }

        for (uint32_t v = 0; v < data.vertices.size(); ++v) {
          const bone_influence& infl = bctx.influences[v];
          vertex& vert = data.vertices[v];
          bool moved = false;
          for (uint32_t b = 0; b < bone_influence::kMaxInfluences; ++b) {
            vert.bone_ids[b] = infl.joint_ids[b];
            vert.bone_weights[b] = infl.weights[b];

            if (infl.joint_ids[b] >= 0 && infl.weights[b] > 0.f) {
              bounding_box& jb = data.skel.joints[infl.joint_ids[b]].influenced_bounds;
              jb.min = glm::min(jb.min, vert.position);
              jb.max = glm::max(jb.max, vert.position);
              moved = true;
            }
          }
          if (!moved && !data.skel.empty()) {
            bounding_box& still = data.skel.unposed_bounds;
            still.min = glm::min(still.min, vert.position);
            still.max = glm::max(still.max, vert.position);
          }
        }
      }

      if (!data.valid()) {
        return { .error = std::format("'{}' contains no importable geometry", file_path.string()), .warnings = std::move(ctx.warnings) };
      }
      if (limits.detail_levels) {
        make_detail_levels(data);
      }

      return { .data = std::move(data), .warnings = std::move(ctx.warnings) };
    }

    model_import_result import_omdl(const filepath& file_path) {
      return { .error = std::format("'{}': .omdl baked models are specified but not implemented yet (lands with asset packs); re-export as .gltf/.glb", file_path.string()) };
    }

  }  // namespace model_importer
}  // namespace other
