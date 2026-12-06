/**
 * \file scripting/dotnet_bindings/scene_bindings.cpp
 **/
#include "scripting/dotnet_bindings/scene_bindings.hpp"

#include <cstring>
#include <format>
#include <string>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "script/scripting_environment.hpp"

#include "object/script_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/scene_system.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_messages.hpp"
#include "scripting/script_values.hpp"

namespace other {
  namespace detail {

    namespace {

      scene* scene_for_bindings = nullptr;

    }  // namespace

    void set_scene_for_bindings(scene* s) {
      scene_for_bindings = s;
    }

    scene* get_scene_for_bindings() {
      return scene_for_bindings;
    }

    scene* get_active_scene() {
      if (scene_for_bindings != nullptr) {
        return scene_for_bindings;
      }
      driver* native_driver = detail::get_dotnet_native_driver_unchecked();
      return native_driver != nullptr ? native_driver->get_kernel().get_core_system<scene_system>().get_active_scene() : nullptr;
    }

    scene* get_active_scene_checked() {
      if (scene_for_bindings != nullptr) {
        return scene_for_bindings;
      }
      OTHER_ASSERT(detail::get_dotnet_native_driver() != nullptr, "Driver pointer is null.");
      auto* env = subsystem<scripting_environment>::get();
      OTHER_ASSERT(env != nullptr, "Scripting environment is not initialized.");
      auto* active_scene = detail::get_dotnet_native_driver()->get_kernel().get_core_system<scene_system>().get_active_scene();
      OTHER_ASSERT(active_scene != nullptr, "Active scene is null.");
      return active_scene;
    }

  }  // namespace detail
  namespace bindings {

    namespace {

      /// text for a caller's buffer: its size, written with its end only when it fits
      int32_t give_text(const std::string_view text, char* out_text, int32_t capacity) {
        const int32_t size = static_cast<int32_t>(text.size());
        if (out_text != nullptr && size < capacity) {
          std::memcpy(out_text, text.data(), text.size());
          out_text[text.size()] = '\0';
        }
        return size;
      }

    }  // namespace

    natural_t native_scene_create_object(const char* name, float x, float y, float z) {
      PROFILE_SECTION("native_scene_create_object");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        CORE_LOG_ERROR("No active scene to create object in.");
        return 0;
      }
      std::string name_str = name;
      scene_object& obj = active_scene->create_object(name_str, glm::vec3(x, y, z));
      return obj.id;
    }

    natural_t native_scene_instantiate_prefab(const char* path, natural_t parent) {
      PROFILE_SECTION("native_scene_instantiate_prefab");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || path == nullptr) {
        return 0;
      }
      scene_object* under = parent != 0 ? active_scene->find_object(parent) : nullptr;
      if (parent != 0 && under == nullptr) {
        CORE_LOG_ERROR("The prefab '{}' was not laid down: the object it was to go under is not in the scene.", path);
        return 0;
      }
      const scene_object* top = active_scene->instantiate_prefab(path, under);
      return top != nullptr ? top->id : 0;
    }

    natural_t native_scene_instantiate_prefab_at(const char* path, natural_t parent, float x, float y, float z, float qx, float qy, float qz, float qw) {
      PROFILE_SECTION("native_scene_instantiate_prefab_at");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || path == nullptr) {
        return 0;
      }
      scene_object* under = parent != 0 ? active_scene->find_object(parent) : nullptr;
      if (parent != 0 && under == nullptr) {
        CORE_LOG_ERROR("The prefab '{}' was not laid down: the object it was to go under is not in the scene.", path);
        return 0;
      }
      const scene::placement placed = { .position = { x, y, z }, .rotation = glm::quat{ qw, qx, qy, qz } };
      const scene_object* top = active_scene->instantiate_prefab(path, under, &placed);
      return top != nullptr ? top->id : 0;
    }

    nbool32 native_scene_get_object_active(natural_t id, nbool32 in_scene) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || !active_scene->has_object(id)) {
        return false;
      }
      return in_scene != 0 ? active_scene->is_active_in_scene(id) : active_scene->is_active(id);
    }

    void native_scene_set_object_active(natural_t id, nbool32 active) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return;
      }
      active_scene->set_object_active(id, active != 0);
    }

    /// the value is copied before anything is sent: what takes the message may send one
    ///  of its own, out of the same bytes
    int32_t native_scene_send_message(natural_t id, const char* name, int32_t kind, const void* data, int32_t count) {
      if (name == nullptr) {
        return -1;
      }
      const value sent = script_values::take(static_cast<script_values::kind>(kind), data, count);
      const opt<size_t> took = script_messages::send(id, name, sent);
      return took.has_value() ? static_cast<int32_t>(*took) : -1;
    }

    natural_t native_scene_duplicate_object(natural_t id) {
      PROFILE_SECTION("native_scene_duplicate_object");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || !active_scene->has_object(id)) {
        return 0;
      }
      const scene_object* copy = active_scene->duplicate_object(id);
      return copy != nullptr ? copy->id : 0;
    }

    natural_t native_scene_object_prefab(natural_t id, char* out_path, int32_t capacity, int32_t* out_size) {
      *out_size = 0;
      scene* active_scene = detail::get_active_scene_checked();
      const scene_object* top = active_scene != nullptr ? active_scene->prefab_instance_of(id) : nullptr;
      if (top == nullptr) {
        return 0;
      }
      *out_size = give_text(top->prefab, out_path, capacity);
      return top->id;
    }

    void native_scene_destroy_object(natural_t id) {
      PROFILE_SECTION("native_scene_destroy_object");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return;
      }
      active_scene->destroy_object(id);
    }

    nbool32 native_scene_has_object(natural_t id) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return false;
      }
      return active_scene->has_object(id);
    }

    const char* native_scene_get_object_name(natural_t id) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return returned_string("");
      }
      const scene_object& obj = active_scene->get_object(id);
      return returned_string(obj.name);
    }

    void native_scene_set_object_name(natural_t id, const char* name) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return;
      }
      active_scene->rename_object(id, (std::string)name);
    }

    void native_scene_get_object_ids(natural_t* out_ids, int32_t* out_count, int32_t max_count) {
      PROFILE_SECTION("native_scene_get_object_ids");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        *out_count = 0;
        return;
      }
      auto ids = active_scene->get_all_object_ids();
      int32_t count = std::min((int32_t)ids.size(), max_count);
      for (int32_t i = 0; i < count; ++i) {
        out_ids[i] = ids[i];
      }
      *out_count = count;
    }

    natural_t native_scene_get_object_count() {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return 0;
      }
      return active_scene->get_object_count();
    }

    natural_t native_scene_find_object_by_name(const char* name) {
      PROFILE_SECTION("native_scene_find_object_by_name");
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return 0;
      }
      std::string name_str = name;
      scene_object* obj = active_scene->find_object(name_str);
      if (obj == nullptr) {
        return 0;
      }
      return obj->id;
    }

    void* native_scene_object_instance(natural_t id) {
      scene* active_scene = detail::get_active_scene();
      if (active_scene == nullptr || subsystem<scripting_environment>::inert || !active_scene->has_object(id)) {
        return nullptr;
      }
      scene_object* named = active_scene->find_object(id);
      if (named == nullptr || named == &active_scene->root_object() || !active_scene->has_component<script_component>(named)) {
        return nullptr;
      }
      return subsystem<scripting_environment>::get()->get_object_instance(active_scene->get_component<script_component>(named)->script_object_id);
    }

    nbool32 native_scene_set_parent(natural_t id, natural_t parent_id, nbool32 keep_world) {
      PROFILE_SECTION("native_scene_set_parent");
      scene* active_scene = detail::get_active_scene();
      if (active_scene == nullptr || !active_scene->has_object(id)) {
        return false;
      }
      const natural_t new_parent = parent_id != 0 ? parent_id : active_scene->root_object().id;
      if (!active_scene->has_object(new_parent)) {
        return false;
      }

      /// reparent keeps the object where it is in the world by working out a new local
      ///  transform; without keep_world the one it had is put back
      const transform local = active_scene->get_transform(id);
      if (!active_scene->reparent_object(id, new_parent)) {
        return false;
      }
      if (!keep_world) {
        active_scene->get_transform(id) = local;
      }
      return true;
    }

    nbool32 native_scene_move_among_siblings(natural_t id, int32_t by) {
      PROFILE_SECTION("native_scene_move_among_siblings");
      scene* active_scene = detail::get_active_scene();
      return active_scene != nullptr && active_scene->has_object(id) && active_scene->move_among_siblings(id, by);
    }

    natural_t native_scene_find_object_with_tag(const char* tag) {
      PROFILE_SECTION("native_scene_find_object_with_tag");
      scene* active_scene = detail::get_active_scene();
      if (active_scene == nullptr || tag == nullptr) {
        return 0;
      }
      const scene_object* found = active_scene->find_object_with_tag(tag);
      return found != nullptr ? found->id : 0;
    }

    void native_scene_find_objects_with_tag(const char* tag, natural_t* out_ids, int32_t* out_count, int32_t max_count) {
      PROFILE_SECTION("native_scene_find_objects_with_tag");
      *out_count = 0;
      scene* active_scene = detail::get_active_scene();
      if (active_scene == nullptr || tag == nullptr) {
        return;
      }
      for (const natural_t id : active_scene->get_all_object_ids()) {
        if (*out_count >= max_count) {
          break;
        }
        if (active_scene->object_has_tag(id, tag)) {
          out_ids[(*out_count)++] = id;
        }
      }
    }

    natural_t native_scene_get_parent_id(natural_t id) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return 0;
      }
      const scene_object* parent = active_scene->get_parent(id);
      return parent != nullptr ? parent->id : 0;
    }

    void native_scene_get_children_ids(natural_t id, natural_t* out_ids, int32_t* out_count, int32_t max_count) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        *out_count = 0;
        return;
      }
      auto ids = active_scene->get_children_ids(id);
      int32_t count = std::min((int32_t)ids.size(), max_count);
      for (int32_t i = 0; i < count; ++i) {
        out_ids[i] = ids[i];
      }
      *out_count = count;
    }

    nbool32 native_scene_object_has_tag(natural_t id, const char* tag) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return false;
      }
      return active_scene->object_has_tag(id, (std::string)tag);
    }

    nbool32 native_scene_add_object_tag(natural_t id, const char* tag) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || tag == nullptr || !active_scene->has_object(id)) {
        return false;
      }
      return active_scene->add_object_tag(id, tag);
    }

    int32_t native_scene_object_tags(natural_t id, char* out_text, int32_t capacity) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || !active_scene->has_object(id)) {
        return 0;
      }
      std::string lines;
      for (const std::string& tag : active_scene->get_object_tags(id)) {
        lines += lines.empty() ? "" : "\n";
        lines += tag;
      }
      return give_text(lines, out_text, capacity);
    }

    uint32_t native_scene_can_tag_object(natural_t id, const char* tag, char* out_why, int32_t capacity) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr || tag == nullptr || !active_scene->has_object(id)) {
        return static_cast<uint32_t>(tag_answer::NOT_A_TAG);
      }
      const tag_answer answer = active_scene->can_tag_object(id, tag);
      give_text(answer == tag_answer::YES ? std::string{} : active_scene->why_not_tag(id, tag), out_why, capacity);
      return static_cast<uint32_t>(answer);
    }

    int32_t native_scene_known_tags(char* out_text, int32_t capacity) {
      PROFILE_SECTION("native_scene_known_tags");
      std::string lines;
      for (const tag_rule& rule : object_tags::rules()) {
        lines += std::format("{}{}\t{}\t{}", lines.empty() ? "" : "\n", rule.name, rule.most, rule.says);
      }
      if (scene* active_scene = detail::get_active_scene_checked(); active_scene != nullptr) {
        for (const std::string& used : active_scene->tags_in_use()) {
          if (object_tags::rule_of(used) == nullptr) {
            lines += std::format("{}{}\t0\t", lines.empty() ? "" : "\n", used);
          }
        }
      }
      return give_text(lines, out_text, capacity);
    }

    void native_scene_remove_object_tag(natural_t id, const char* tag) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return;
      }
      active_scene->remove_object_tag(id, (std::string)tag);
    }

    nbool32 native_scene_get_object_visible(natural_t id) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return false;
      }
      return active_scene->get_object(id).visible;
    }

    void native_scene_set_object_visible(natural_t id, nbool32 visible) {
      scene* active_scene = detail::get_active_scene_checked();
      if (active_scene == nullptr) {
        return;
      }
      active_scene->set_object_visible(id, visible != 0);
    }

    uint64_t native_scene_revision() {
      const scene* active_scene = detail::get_active_scene();
      return active_scene != nullptr ? active_scene->revision() : 0;
    }

    const char* native_scene_get_name() {
      const scene* active_scene = detail::get_active_scene();
      return returned_string(active_scene != nullptr ? std::string_view{ active_scene->name } : std::string_view{});
    }

    void native_scene_get_clear_color(float* out_color) {
      OTHER_ASSERT(out_color != nullptr, "A scene's clear colour is written somewhere.");
      scene* active_scene = detail::get_active_scene();
      const glm::vec4 color = active_scene != nullptr ? active_scene->get_storage().clear_color : glm::vec4{ 0.f, 0.f, 0.f, 1.f };
      for (int32_t i = 0; i < 4; ++i) {
        out_color[i] = color[i];
      }
    }

    void native_scene_set_clear_color(float r, float g, float b, float a) {
      scene* active_scene = detail::get_active_scene();
      if (active_scene != nullptr) {
        active_scene->get_storage().clear_color = glm::vec4{ r, g, b, a };
      }
    }

    nbool32 native_scene_is_playing() {
      const scene* active_scene = detail::get_active_scene();
      return active_scene != nullptr && active_scene->is_playing();
    }

    void native_scene_get_top_ids(natural_t* out_ids, int32_t* out_count, int32_t max_count) {
      *out_count = 0;
      scene* active_scene = detail::get_active_scene();
      if (active_scene == nullptr) {
        return;
      }
      for (const natural_t id : active_scene->get_children_ids(active_scene->root_object().id)) {
        if (*out_count >= max_count) {
          break;
        }
        out_ids[(*out_count)++] = id;
      }
    }

    nbool32 native_scene_change(const char* scene_name) {
      driver* native_driver = detail::get_dotnet_native_driver_unchecked();
      if (native_driver == nullptr || scene_name == nullptr || !native_driver->get_kernel().has_core_system<scene_system>()) {
        return false;
      }
      return native_driver->get_kernel().get_core_system<scene_system>().request_scene_change(scene_name) == scene_change_answer::ACCEPTED;
    }

    nbool32 native_scene_load(const char* scene_name) {
      driver* native_driver = detail::get_dotnet_native_driver_unchecked();
      if (native_driver == nullptr || scene_name == nullptr || !native_driver->get_kernel().has_core_system<scene_system>()) {
        return false;
      }
      return native_driver->get_kernel().get_core_system<scene_system>().request_scene_load(scene_name);
    }

    int32_t native_scene_state_of(const char* scene_name) {
      driver* native_driver = detail::get_dotnet_native_driver_unchecked();
      if (native_driver == nullptr || scene_name == nullptr || !native_driver->get_kernel().has_core_system<scene_system>()) {
        return static_cast<int32_t>(scene_load_state::UNKNOWN);
      }
      return static_cast<int32_t>(native_driver->get_kernel().get_core_system<scene_system>().load_state_of(scene_name));
    }

  }  // namespace bindings
}  // namespace other