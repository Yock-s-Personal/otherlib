/**
 * \file gpu_resource/material.cpp
 **/
#include "gpu_resource/material.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>

#include "core/fnv.hpp"
#include "core/profiler.hpp"

namespace other {

  namespace {

    constinit material_declarations_reader declarations_reader = nullptr;

    std::string float_text(float number) {
      if (!std::isfinite(number)) {
        return "0.0";
      }
      std::string text = std::format("{}", number);
      if (text.find_first_of(".e") == std::string::npos) {
        text += ".0";
      }
      return text;
    }

    /// a whole number or a truth, which a material_value keeps as the bits of its x
    opt<int32_t> whole_of(const material& mat, const std::string_view name) {
      const auto found = mat.params.find(FNV(name));
      if (found == mat.params.end() || (found->second.value_kind != material_value::kind::I32 && found->second.value_kind != material_value::kind::B32)) {
        return std::nullopt;
      }
      int32_t whole = 0;
      std::memcpy(&whole, &found->second.data.x, sizeof(whole));
      return whole;
    }

  }  // namespace

  material_surface surface_of(const material* mat) {
    material_surface surface;
    if (mat == nullptr) {
      return surface;
    }
    if (const opt<int32_t> mode = whole_of(*mat, "alpha_mode"); mode.has_value() && *mode >= 0 && *mode < static_cast<int32_t>(std::size(kAlphaModeWords))) {
      surface.alpha = static_cast<alpha_mode>(*mode);
    }
    surface.two_sided = whole_of(*mat, "two_sided").value_or(0) != 0;
    return surface;
  }

  bool same_material_values(const material& a, const material& b) {
    if (a.params.size() != b.params.size() || a.surface_path != b.surface_path) {
      return false;
    }
    for (const auto& [hash, value] : a.params) {
      const auto other = b.params.find(hash);
      if (other == b.params.end() || other->second.value_kind != value.value_kind || other->second.data != value.data) {
        return false;
      }
    }
    /// a slot with no path is a slot the material does not have
    const auto textures_of = [](const material& mat) -> ostd::map<natural_t, std::string> {
      ostd::map<natural_t, std::string> set;
      for (const auto& [slot, path] : mat.texture_paths) {
        if (!path.empty()) {
          set[slot] = path;
        }
      }
      return set;
    };
    return textures_of(a) == textures_of(b);
  }

  std::string material_value_text(const material_value& value) {
    switch (value.value_kind) {
      case material_value::kind::F32: return float_text(value.data.x);
      case material_value::kind::VEC2: return std::format("[{}, {}]", float_text(value.data.x), float_text(value.data.y));
      case material_value::kind::VEC3: return std::format("[{}, {}, {}]", float_text(value.data.x), float_text(value.data.y), float_text(value.data.z));
      case material_value::kind::VEC4: return std::format("[{}, {}, {}, {}]", float_text(value.data.x), float_text(value.data.y), float_text(value.data.z), float_text(value.data.w));
      case material_value::kind::I32: {
        int32_t whole = 0;
        std::memcpy(&whole, &value.data.x, sizeof(whole));
        return std::format("{}", whole);
      }

      case material_value::kind::B32: {
        int32_t truth = 0;
        std::memcpy(&truth, &value.data.x, sizeof(truth));
        return truth != 0 ? "true" : "false";
      }

      default: return "0.0";
    }
  }

  ostd::vector<std::string> material_param_order(const material& mat, std::span<const std::string> first) {
    ostd::vector<std::string> names;
    for (const std::string& name : first) {
      if (mat.params.contains(FNV(name)) && !std::ranges::contains(names, name)) {
        names.push_back(name);
      }
    }
    ostd::vector<std::string> others;
    for (const auto& [hash, name] : mat.param_names) {
      if (mat.params.contains(hash) && !std::ranges::contains(names, name)) {
        others.push_back(name);
      }
    }
    std::ranges::sort(others);
    names.append_range(others);
    return names;
  }

  ostd::vector<std::string> material_texture_order(const material& mat) {
    ostd::vector<std::string> names;
    for (const auto& [hash, name] : mat.texture_names) {
      const auto path = mat.texture_paths.find(hash);
      if (path != mat.texture_paths.end() && !path->second.empty()) {
        names.push_back(name);
      }
    }
    std::ranges::sort(names);
    return names;
  }

  void set_material_declarations_reader(const material_declarations_reader reader) {
    declarations_reader = reader;
  }

  material_parse_result read_material_file(const filepath& path) {
    PROFILE_SECTION("read_material_file");
    const filepath extension = path.extension();
    if (extension == ".omat" || extension == ".toml") {
      return { .error = std::format("'{}' is a material written as TOML, which is no longer read: write it as a file of declarations (.oass)", path.string()) };
    }
    if (declarations_reader == nullptr) {
      return { .error = std::format("'{}' is a file of declarations, and nothing that reads one has been started", path.string()) };
    }
    return declarations_reader(path);
  }

}  // namespace other
