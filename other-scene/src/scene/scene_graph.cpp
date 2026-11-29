/**
 * \file scene/scene_graph.cpp
 **/
#include "scene/scene_graph.hpp"

#include "core/profiler.hpp"

namespace other {

  scene_graph::~scene_graph() {
    PROFILE_SECTION("scene_graph::~scene_graph");
    g.clear();
  }

  bool scene_graph::has_scene(natural_t id) const {
    return g.find_item([&id](const scene& s) {
      return s.id == id;
    }) != nullptr;
  }

  bool scene_graph::has_scene(const std::string_view name) const {
    return g.find_item([&name](const scene& s) {
      return s.name == name;
    }) != nullptr;
  }

  std::pair<natural_t, scene*> scene_graph::create_new_scene(const std::string_view name) {
    PROFILE_SECTION("scene_graph::create_new_scene");
    auto ids = id_pairs.emplace_back() = { .node_id = g.add_node(scene(name)), .scene_hash = FNV(name) };
    return { ids.scene_hash, g.ptr_to_node_value(ids.node_id) };
  }

  std::pair<uint64_t, scene*> scene_graph::load_scene(const filepath& scene_path) {
    OTHER_ASSERT(std::filesystem::exists(scene_path), "Scene file '{}' does not exist.", scene_path.string());
    PROFILE_SECTION("scene_graph::load_scene");
    if (has_scene(scene_path.stem().string())) {
      CORE_LOG_WARN("Scene with name [{}] already exists in the scene graph. Cannot load duplicate scene.", scene_path.stem().string());
      const scene* existing_scene = g.find_item([&scene_path](const scene& s) { return s.name == scene_path.stem().string(); });
      OTHER_ASSERT(existing_scene != nullptr, "Scene with name [{}] not found in scene graph after confirming its existence.", scene_path.stem().string());
      return { existing_scene->id, find_scene(existing_scene->id) };
    }

    auto [scene_id, scene_ptr] = create_new_scene(scene_path.stem().string());
    OTHER_ASSERT(scene_ptr != nullptr, "Failed to create new scene for loading scene file '{}'.", scene_path.string());
    scene_ptr->script_path = scene_path;
    return { scene_id, scene_ptr };
  }

  void scene_graph::remove_scene(natural_t id) {
    PROFILE_SECTION("scene_graph::remove_scene");
    auto itr = std::ranges::find(id_pairs, id, &scene_graph::id_pair::scene_hash);
    OTHER_ASSERT(itr != id_pairs.end(), "Scene with ID {} not found in ID pairs.", id);
    g.remove_node(itr->node_id);
    id_pairs.erase(itr);
  }

  natural_t scene_graph::get_id_of_scene(const std::string_view name) const {
    return FNV(name);
  }

  scene* scene_graph::find_scene(const filepath& scene_path) {
    std::string scene_name = scene_path.stem().string();
    return find_scene(scene_name);
  }

  scene* scene_graph::find_scene(const std::string& name) {
    /// a scene's id is made from its name; where it sits in the graph is another number.
    ///  a name no scene has is what is being asked, not an error
    const natural_t id = get_id_of_scene(name);
    if (id == 0 || !has_scene(id)) {
      return nullptr;
    }
    return find_scene(id);
  }

  scene* scene_graph::find_scene(natural_t id) {
    auto id_itr = std::ranges::find(id_pairs, id, &scene_graph::id_pair::scene_hash);
    if (id_itr == id_pairs.end()) {
      CORE_LOG_ERROR("Scene with ID {} not found in ID pairs.", id);
      return nullptr;
    }
    return get_scene(id_itr->node_id);
  }

  void scene_graph::clear() {
    PROFILE_SECTION("scene_graph::clear");
    g.clear();
  }

  scene* scene_graph::get_scene(const std::string_view id) {
    return find_scene(std::string{ id });
  }

  scene* scene_graph::get_scene(natural_t id) {
    return g.ptr_to_node_value(id);
  }

}  // namespace other