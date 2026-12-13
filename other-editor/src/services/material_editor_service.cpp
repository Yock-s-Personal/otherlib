/**
 * \file services/material_editor_service.cpp
 **/
#include "services/material_editor_service.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <format>

#include "core/fnv.hpp"
#include "core/profiler.hpp"

#include "render/material_declarations.hpp"

namespace other {
  namespace {

    constexpr size_t kMostSteps = 256;

    std::string_view kind_name(material_value::kind kind) {
      switch (kind) {
        case material_value::kind::F32: return "a number";
        case material_value::kind::VEC2: return "two numbers";
        case material_value::kind::VEC3: return "three numbers";
        case material_value::kind::VEC4: return "four numbers";
        case material_value::kind::I32: return "a whole number";
        case material_value::kind::B32: return "true or false";
        default: return "a value";
      }
    }

  }  // namespace

  int64_t material_editor_service::file_written_at(const filepath& file) {
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(file, ec);
    return ec ? 0 : static_cast<int64_t>(written.time_since_epoch().count());
  }

  void material_editor_service::changed() {
    ++changes;
    if (show) {
      show(working);
    }
  }

  std::string material_editor_service::read(const filepath& file, material& into) const {
    material_parse_result parsed = read_material_file(file);
    if (!parsed.success()) {
      return parsed.error;
    }
    into = std::move(*parsed.mat);
    if (resolve_textures) {
      resolve_textures(into, file);
    }
    return {};
  }

  ostd::vector<std::string> material_editor_service::layout_order() const {
    ostd::vector<std::string> names;
    if (const material_layout* declared = layout ? layout() : nullptr; declared != nullptr) {
      for (const material_layout::param& param : declared->params) {
        names.push_back(param.name);
      }
    }
    return names;
  }

  std::string material_editor_service::open(const filepath& file) {
    PROFILE_SECTION("material_editor_service::open");
    material read_now;
    if (std::string refusal = read(file, read_now); !refusal.empty()) {
      return refusal;
    }

    opened = true;
    path = file;
    saved = read_now;
    working = std::move(read_now);
    saved_at = written_at(file);
    disk_changed = false;
    undone.clear();
    redone.clear();
    open_step.reset();
    changed();
    return {};
  }

  void material_editor_service::close() {
    if (!opened) {
      return;
    }
    opened = false;
    path.clear();
    saved = {};
    working = {};
    disk_changed = false;
    undone.clear();
    redone.clear();
    open_step.reset();
    ++changes;
  }

  ostd::vector<material_editor_service::row> material_editor_service::rows() const {
    ostd::vector<row> all;
    if (!opened) {
      return all;
    }

    if (const material_layout* declared = layout ? layout() : nullptr; declared != nullptr) {
      for (const material_layout::param& param : declared->params) {
        row listed = { .name = param.name, .kind = param.kind, .value = param.default_value, .otherwise = param.default_value, .in_layout = true };
        /// a value of another kind than the layout's is not what is drawn: it is left as
        ///  the layout has it, and stays in the file until it is set here
        if (const auto own = working.params.find(param.name_hash); own != working.params.end() && own->second.value_kind == param.kind) {
          listed.value = own->second;
          listed.set = true;
        }
        all.push_back(std::move(listed));
      }
    }
    /// the numbers of its own shader, which the shader's file gives where the material does not
    if (const surface_shader* own = surface_of ? surface_of(working.surface_hash) : nullptr; own != nullptr) {
      for (const surface_param& param : own->params) {
        if (param.picture || std::ranges::contains(all, param.name, &row::name)) {
          continue;
        }
        all.push_back({ .name = param.name,
                        .kind = param.starting.value_kind,
                        .value = surface_value_of(param, &working),
                        .otherwise = param.starting,
                        .set = working.params.contains(param.name_hash),
                        .in_surface = true });
      }
    }
    /// what the material has that the layout does not: shown as it is and kept
    for (const std::string& name : material_param_order(working)) {
      if (std::ranges::contains(all, name, &row::name)) {
        continue;
      }
      const material_value& own = working.params.at(FNV(name));
      all.push_back({ .name = name, .kind = own.value_kind, .value = own, .otherwise = own, .set = true });
    }
    return all;
  }

  ostd::vector<material_editor_service::slot> material_editor_service::slots() const {
    ostd::vector<slot> all;
    if (!opened) {
      return all;
    }
    const auto path_of = [this](natural_t hash) -> std::string {
      const auto found = working.texture_paths.find(hash);
      return found != working.texture_paths.end() ? found->second : std::string{};
    };

    if (const material_layout* declared = layout ? layout() : nullptr; declared != nullptr) {
      for (const material_layout::texture_slot& known : declared->texture_slots) {
        all.push_back({ .name = known.name, .path = path_of(known.name_hash), .in_layout = true });
      }
    }
    if (const surface_shader* own = surface_of ? surface_of(working.surface_hash) : nullptr; own != nullptr) {
      for (const surface_param& param : own->params) {
        if (param.picture && !std::ranges::contains(all, param.name, &slot::name)) {
          all.push_back({ .name = param.name, .path = path_of(param.name_hash), .in_surface = true });
        }
      }
    }
    for (const std::string& name : material_texture_order(working)) {
      if (!std::ranges::contains(all, name, &slot::name)) {
        all.push_back({ .name = name, .path = path_of(FNV(name)) });
      }
    }
    return all;
  }

  std::string material_editor_service::set_value(const std::string_view name, const material_value& value) {
    if (!opened) {
      return "No material is open.";
    }
    if (name.empty()) {
      return "A parameter has a name.";
    }
    const natural_t hash = FNV(name);
    if (const material_layout* declared = layout ? layout() : nullptr; declared != nullptr) {
      const auto known = std::ranges::find(declared->params, hash, &material_layout::param::name_hash);
      if (known != declared->params.end() && known->kind != value.value_kind) {
        return std::format("'{}' is {} in the pipeline's layout, and was given {}.", name, kind_name(known->kind), kind_name(value.value_kind));
      }
    }
    if (const auto own = working.params.find(hash); own != working.params.end() && own->second.value_kind == value.value_kind && own->second.data == value.data) {
      return {};
    }

    const bool alone = !open_step.has_value();
    if (alone) {
      begin_step(std::format("Change {}", name));
    }
    working.params[hash] = value;
    working.param_names[hash] = std::string{ name };
    changed();
    if (alone) {
      end_step();
    }
    return {};
  }

  std::string material_editor_service::unset_value(const std::string_view name) {
    if (!opened) {
      return "No material is open.";
    }
    const natural_t hash = FNV(name);
    if (!working.params.contains(hash)) {
      return {};
    }

    const bool alone = !open_step.has_value();
    if (alone) {
      begin_step(std::format("Leave {} to the Layout", name));
    }
    working.params.erase(hash);
    working.param_names.erase(hash);
    changed();
    if (alone) {
      end_step();
    }
    return {};
  }

  std::string material_editor_service::set_texture(const std::string_view slot_name, const std::string_view texture_path) {
    if (!opened) {
      return "No material is open.";
    }
    if (slot_name.empty()) {
      return "A texture's slot has a name.";
    }
    const natural_t hash = FNV(slot_name);
    const auto own = working.texture_paths.find(hash);
    if ((own == working.texture_paths.end() ? std::string_view{} : std::string_view{ own->second }) == texture_path) {
      return {};
    }

    const bool alone = !open_step.has_value();
    if (alone) {
      begin_step(texture_path.empty() ? std::format("Clear the {} Texture", slot_name) : std::format("Change the {} Texture", slot_name));
    }
    working.texture_hashes.erase(hash);
    if (texture_path.empty()) {
      working.texture_paths.erase(hash);
      working.texture_names.erase(hash);
    } else {
      working.texture_paths[hash] = std::string{ texture_path };
      working.texture_names[hash] = std::string{ slot_name };
      if (resolve_textures) {
        resolve_textures(working, path);
      }
    }
    changed();
    if (alone) {
      end_step();
    }
    return {};
  }

  std::string material_editor_service::set_surface(const std::string_view shader_path) {
    if (!opened) {
      return "No material is open.";
    }
    if (working.surface_path == shader_path) {
      return {};
    }

    const bool alone = !open_step.has_value();
    if (alone) {
      begin_step(shader_path.empty() ? "Take the Surface Shader Away" : "Change the Surface Shader");
    }
    working.surface_path = std::string{ shader_path };
    working.surface_hash = 0;
    if (resolve_textures) {
      resolve_textures(working, path);
    }
    changed();
    if (alone) {
      end_step();
    }
    return !shader_path.empty() && working.surface_hash == 0 && resolve_textures ? std::string{ "That file is not read as a surface shader: the log says why." } : std::string{};
  }

  void material_editor_service::begin_step(const std::string_view name) {
    if (!opened || open_step.has_value()) {
      return;
    }
    open_step = step{ .name = std::string{ name }, .before = working };
  }

  void material_editor_service::end_step() {
    if (!open_step.has_value()) {
      return;
    }
    /// a step in which nothing changed is no step
    if (!same_material_values(open_step->before, working)) {
      undone.push_back(std::move(*open_step));
      if (undone.size() > kMostSteps) {
        undone.erase(undone.begin());
      }
      redone.clear();
      ++changes;
    }
    open_step.reset();
  }

  void material_editor_service::undo() {
    if (undone.empty() || open_step.has_value()) {
      return;
    }
    step back = std::move(undone.back());
    undone.pop_back();
    redone.push_back({ .name = back.name, .before = working });
    working = std::move(back.before);
    changed();
  }

  void material_editor_service::redo() {
    if (redone.empty() || open_step.has_value()) {
      return;
    }
    step forward = std::move(redone.back());
    redone.pop_back();
    undone.push_back({ .name = forward.name, .before = working });
    working = std::move(forward.before);
    changed();
  }

  std::string material_editor_service::save() {
    PROFILE_SECTION("material_editor_service::save");
    if (!opened) {
      return "No material is open.";
    }
    end_step();
    const ostd::vector<std::string> order = layout_order();
    if (std::string refusal = write_material_file(path, working, order); !refusal.empty()) {
      return refusal;
    }
    saved = working;
    saved_at = written_at(path);
    disk_changed = false;
    ++changes;
    if (apply) {
      apply(path, working);
    }
    return {};
  }

  bool material_editor_service::check_disk() {
    if (!opened) {
      return false;
    }
    const int64_t now = written_at(path);
    if (now == saved_at) {
      return disk_changed;
    }
    saved_at = now;

    material on_disk;
    if (!read(path, on_disk).empty()) {
      /// half written, or gone: looked at again the next time
      saved_at = 0;
      return disk_changed;
    }
    if (same_material_values(on_disk, saved)) {
      return disk_changed;
    }
    if (dirty()) {
      disk_changed = true;
      ++changes;
      return true;
    }

    /// nothing of the editor's own to lose: it follows the file, and the steps that
    ///  led to what the file was are no longer steps from what it is
    saved = on_disk;
    working = std::move(on_disk);
    undone.clear();
    redone.clear();
    open_step.reset();
    changed();
    return false;
  }

  std::string material_editor_service::reload() {
    if (!opened) {
      return "No material is open.";
    }
    const filepath again = path;
    return open(again);
  }

  void material_editor_service::keep_copy() {
    if (disk_changed) {
      disk_changed = false;
      ++changes;
    }
  }

  std::string material_editor_service::create(const filepath& file) {
    PROFILE_SECTION("material_editor_service::create");
    const std::string name = file.stem().string();
    const bool named = !name.empty() && std::isalpha(static_cast<unsigned char>(name.front())) != 0 &&
      std::ranges::all_of(name, [](const char c) -> bool { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_'; });
    if (!named) {
      return "A material's name begins with a letter and has letters, digits, '-' and '_' in it.";
    }
    if (file.extension() != ".oass") {
      return "A material is a file of declarations: its file's name ends in '.oass'.";
    }
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
      return std::format("There is a '{}' there already.", file.filename().string());
    }

    /// what the layout would decide anyway, said, so that the file shows what can be changed
    material made;
    made.name = name;
    if (const material_layout* declared = layout ? layout() : nullptr; declared != nullptr) {
      for (const material_layout::param& param : declared->params) {
        made.params[param.name_hash] = param.default_value;
        made.param_names[param.name_hash] = param.name;
      }
    }
    return write_material_file(file, made, layout_order());
  }

}  // namespace other
