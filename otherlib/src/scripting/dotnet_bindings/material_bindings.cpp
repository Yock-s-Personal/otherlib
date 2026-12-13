/**
 * \file scripting/dotnet_bindings/material_bindings.cpp
 **/
#include "scripting/dotnet_bindings/material_bindings.hpp"

#include <cstring>
#include <string_view>

#include "core/fnv.hpp"
#include "core/profiler.hpp"
#include "core/subsystem.hpp"
#include "file/path_helpers.hpp"

#include "renderer/material_layout.hpp"
#include "renderer/render_pipeline.hpp"
#include "renderer/renderer.hpp"
#include "renderer/renderer_backend.hpp"

#include "object/render_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "render/material_declarations.hpp"
#include "scripting/dotnet_bindings/driver_bindings.hpp"
#include "scripting/dotnet_bindings/scene_bindings.hpp"
#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_of(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

      const material* loaded(natural_t handle) {
        renderer_backend* backend = subsystem<renderer_backend>::get();
        return backend != nullptr && handle != 0 ? backend->get_material(handle) : nullptr;
      }

      const material_layout* layout_of(const char* pipeline) {
        driver* host = detail::get_dotnet_native_driver_unchecked();
        if (host == nullptr || !host->rendering_enabled()) {
          return nullptr;
        }
        const render_pipeline* found = host->get_renderer().get_pipeline(text_of(pipeline));
        return found != nullptr && found->get_definition().materials.has_value() ? &*found->get_definition().materials : nullptr;
      }

    }  // namespace

    void material_value_floats(const material_value& value, float* out_four) {
      if (value.value_kind == material_value::kind::I32 || value.value_kind == material_value::kind::B32) {
        int32_t whole = 0;
        std::memcpy(&whole, &value.data.x, sizeof(whole));
        out_four[0] = static_cast<float>(whole);
        out_four[1] = out_four[2] = out_four[3] = 0.f;
        return;
      }
      std::memcpy(out_four, &value.data, sizeof(float) * 4);
    }

    opt<material_value> material_value_of(int32_t kind, const float* four) {
      if (four == nullptr) {
        return std::nullopt;
      }
      switch (static_cast<material_value::kind>(kind)) {
        case material_value::kind::F32: return material_value::from(four[0]);
        case material_value::kind::VEC2: return material_value::from(glm::vec2{ four[0], four[1] });
        case material_value::kind::VEC3: return material_value::from(glm::vec3{ four[0], four[1], four[2] });
        case material_value::kind::VEC4: return material_value::from(glm::vec4{ four[0], four[1], four[2], four[3] });
        case material_value::kind::I32: return material_value::from(static_cast<int32_t>(four[0]));
        case material_value::kind::B32: return material_value::from(four[0] != 0.f);
        default: return std::nullopt;
      }
    }

    natural_t native_material_find(const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_find");
      const asset_handler* assets = script_assets::handler();
      const std::string_view asked = text_of(path);
      if (assets == nullptr || asked.empty()) {
        return 0;
      }
      /// read as any asset path is: it may name a mount
      const asset_path resolved = find_asset_path(asked);
      return native_material_of_asset(assets->get_asset_id_from_path(resolved.found() ? resolved.resolved : filepath{ asked }));
    }

    natural_t native_material_of_asset(natural_t asset_id) {
      const asset_handler* assets = script_assets::handler();
      const natural_t handle = assets != nullptr && asset_id != 0 ? assets->get_asset_hash(asset_id) : 0;
      return loaded(handle) != nullptr ? handle : 0;
    }

    natural_t native_material_of_object(natural_t object_id) {
      ASSERT_MAIN_THREAD();
      scene* active = detail::get_active_scene_checked();
      if (active == nullptr || !active->has_component<render_component>(object_id)) {
        return 0;
      }
      const render_component* drawn = active->get_component<render_component>(object_id);
      return drawn != nullptr ? native_material_of_asset(drawn->material_asset_id) : 0;
    }

    const char* native_material_name(natural_t material) {
      const struct material* found = loaded(material);
      return returned_string(found != nullptr ? std::string_view{ found->name } : std::string_view{});
    }

    nbool32 native_material_get(natural_t material, const char* name, int32_t* out_kind, float* out_four) {
      const struct material* found = loaded(material);
      if (found == nullptr) {
        return false;
      }
      const auto value = found->params.find(FNV(text_of(name)));
      if (value == found->params.end()) {
        return false;
      }
      *out_kind = static_cast<int32_t>(value->second.value_kind);
      material_value_floats(value->second, out_four);
      return true;
    }

    nbool32 native_material_set(natural_t material, const char* name, int32_t kind, const float* four) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_set");
      const struct material* found = loaded(material);
      const opt<material_value> value = material_value_of(kind, four);
      const std::string_view named = text_of(name);
      if (found == nullptr || !value.has_value() || named.empty()) {
        return false;
      }
      const natural_t hash = FNV(named);
      if (const auto now = found->params.find(hash); now != found->params.end() && now->second.value_kind == value->value_kind && now->second.data == value->data) {
        return true;
      }

      /// the material every object with it shares, while it is loaded: its file is not
      ///  written, and loading it again gives what the file has
      struct material changed = *found;
      changed.params[hash] = *value;
      changed.param_names[hash] = std::string{ named };
      subsystem<renderer_backend>::get()->update_material(material, std::move(changed));
      return true;
    }

    natural_t native_material_make(const char* name) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_make");
      asset_handler* assets = script_assets::handler();
      const std::string_view named = text_of(name);
      if (assets == nullptr || named.empty() || subsystem<renderer_backend>::get() == nullptr) {
        return 0;
      }
      const natural_t made = assets->add_material_asset(std::string{ named }, {});
      return made != 0 ? assets->get_asset_hash(made) : 0;
    }

    natural_t native_material_copy(natural_t material, const char* name) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_copy");
      asset_handler* assets = script_assets::handler();
      const struct material* found = loaded(material);
      const std::string_view named = text_of(name);
      if (assets == nullptr || found == nullptr || named.empty()) {
        return 0;
      }
      const natural_t made = assets->add_material_asset(std::string{ named }, *found);
      return made != 0 ? assets->get_asset_hash(made) : 0;
    }

    const char* native_material_path(natural_t material) {
      const asset_handler* assets = script_assets::handler();
      const natural_t asset_id = assets != nullptr && loaded(material) != nullptr ? assets->get_asset_id_by_path_hash(material) : 0;
      return returned_string(asset_id != 0 ? script_assets::path(asset_id) : std::string{});
    }

    nbool32 native_material_set_texture(natural_t material, const char* slot, const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_set_texture");
      const asset_handler* assets = script_assets::handler();
      const struct material* found = loaded(material);
      const std::string_view named = text_of(slot);
      if (assets == nullptr || found == nullptr || named.empty()) {
        return false;
      }
      const natural_t slot_hash = FNV(named);
      const std::string_view asked = text_of(path);

      /// the material every object with it shares, as a value set is
      struct material changed = *found;
      changed.texture_names[slot_hash] = std::string{ named };
      changed.texture_paths[slot_hash] = std::string{ asked };
      if (asked.empty()) {
        changed.texture_hashes.erase(slot_hash);
      } else {
        /// why a path leads to no texture is said where it is read
        const natural_t texture_id = script_assets::of_path(asked, asset::TEXTURE);
        if (texture_id == 0) {
          return false;
        }
        changed.texture_hashes[slot_hash] = assets->get_asset_hash(texture_id);
      }
      subsystem<renderer_backend>::get()->update_material(material, std::move(changed));
      return true;
    }

    nbool32 native_material_set_surface(natural_t material, const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_set_surface");
      const struct material* found = loaded(material);
      if (found == nullptr) {
        return false;
      }
      const std::string_view asked = text_of(path);
      struct material changed = *found;
      changed.surface_path = std::string{ asked };
      changed.surface_hash = 0;
      if (!asked.empty()) {
        const asset_path file = find_asset_path(asked);
        if (!file.found()) {
          CORE_LOG_ERROR("A material was not given a surface shader: the path '{}' {}.", asked, file.problem.empty() ? std::string{ "leads nowhere" } : file.problem);
          return false;
        }
        /// why a file is no surface shader is said where it is read
        changed.surface_hash = subsystem<renderer_backend>::get()->load_surface_shader(file.resolved);
        if (changed.surface_hash == 0) {
          return false;
        }
      }
      subsystem<renderer_backend>::get()->update_material(material, std::move(changed));
      return true;
    }

    const char* native_material_get_surface(natural_t material) {
      const struct material* found = loaded(material);
      return returned_string(found != nullptr ? std::string_view{ found->surface_path } : std::string_view{});
    }

    int32_t native_material_surface_param_count(natural_t material) {
      const struct material* found = loaded(material);
      const surface_shader* own = found != nullptr ? subsystem<renderer_backend>::get()->get_surface_shader(found->surface_hash) : nullptr;
      return own != nullptr ? static_cast<int32_t>(own->params.size()) : 0;
    }

    const char* native_material_surface_param_at(natural_t material, int32_t index, int32_t* out_kind, float* out_default) {
      const struct material* found = loaded(material);
      const surface_shader* own = found != nullptr ? subsystem<renderer_backend>::get()->get_surface_shader(found->surface_hash) : nullptr;
      if (own == nullptr || index < 0 || static_cast<size_t>(index) >= own->params.size()) {
        *out_kind = 0;
        return returned_string({});
      }
      const surface_param& param = own->params[index];
      *out_kind = param.picture ? -1 : static_cast<int32_t>(param.starting.value_kind);
      material_value_floats(param.starting, out_default);
      return returned_string(param.name);
    }

    const char* native_material_get_texture(natural_t material, const char* slot) {
      const struct material* found = loaded(material);
      if (found == nullptr) {
        return returned_string({});
      }
      const auto path = found->texture_paths.find(FNV(text_of(slot)));
      return returned_string(path != found->texture_paths.end() ? std::string_view{ path->second } : std::string_view{});
    }

    nbool32 native_material_release(natural_t material) {
      ASSERT_MAIN_THREAD();
      asset_handler* assets = script_assets::handler();
      const natural_t asset_id = assets != nullptr && material != 0 ? assets->get_asset_id_by_path_hash(material) : 0;
      const asset* held = asset_id != 0 ? assets->get_asset(asset_id) : nullptr;
      if (held == nullptr || held->asset_type != asset::MATERIAL || !held->load_path.empty()) {
        return false;
      }
      assets->unload_asset(asset_id);
      return true;
    }

    const char* native_material_save(natural_t material, const char* path) {
      ASSERT_MAIN_THREAD();
      PROFILE_SECTION("bindings::native_material_save");
      const struct material* found = loaded(material);
      if (found == nullptr) {
        return returned_string("The material is not loaded.");
      }
      std::string why;
      const filepath file = script_assets::file_to_write(text_of(path), why);
      if (file.empty()) {
        return returned_string(why);
      }
      /// a material's file names its textures from its own folder, and a script from anywhere
      struct material written = *found;
      if (const asset_path own = find_asset_path(written.surface_path); !written.surface_path.empty() && own.found()) {
        const filepath from_file = own.resolved.lexically_relative(file.parent_path());
        written.surface_path = (from_file.empty() ? own.resolved : from_file).generic_string();
      }
      for (auto& [slot, given] : written.texture_paths) {
        if (const asset_path texture = find_asset_path(given); texture.found()) {
          const filepath from_file = texture.resolved.lexically_relative(file.parent_path());
          given = (from_file.empty() ? texture.resolved : from_file).generic_string();
        }
      }
      return returned_string(write_material_file(file, written));
    }

    int32_t native_material_layout_param_count(const char* pipeline) {
      const material_layout* layout = layout_of(pipeline);
      return layout != nullptr ? static_cast<int32_t>(layout->params.size()) : 0;
    }

    const char* native_material_layout_param_at(const char* pipeline, int32_t index, int32_t* out_kind, float* out_default) {
      const material_layout* layout = layout_of(pipeline);
      if (layout == nullptr || index < 0 || static_cast<size_t>(index) >= layout->params.size()) {
        *out_kind = 0;
        return returned_string({});
      }
      const material_layout::param& param = layout->params[index];
      *out_kind = static_cast<int32_t>(param.kind);
      material_value_floats(param.default_value, out_default);
      return returned_string(param.name);
    }

    int32_t native_material_layout_slot_count(const char* pipeline) {
      const material_layout* layout = layout_of(pipeline);
      return layout != nullptr ? static_cast<int32_t>(layout->texture_slots.size()) : 0;
    }

    const char* native_material_layout_slot_at(const char* pipeline, int32_t index) {
      const material_layout* layout = layout_of(pipeline);
      const bool there = layout != nullptr && index >= 0 && static_cast<size_t>(index) < layout->texture_slots.size();
      return returned_string(there ? std::string_view{ layout->texture_slots[index].name } : std::string_view{});
    }

  }  // namespace bindings
}  // namespace other
