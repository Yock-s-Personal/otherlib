/**
 * \file gpu_resource/material.cpp
 **/
#include "gpu_resource/material.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>

#include <toml++/toml.hpp>

#include "core/fnv.hpp"
#include "core/profiler.hpp"

namespace other {

  namespace {

    opt<material_value> value_from_node(const toml::node& node) {
      if (node.is_floating_point()) {
        return material_value::from(static_cast<float>(node.as_floating_point()->get()));
      }
      if (node.is_boolean()) {
        return material_value::from(node.as_boolean()->get());
      }
      if (node.is_integer()) {
        return material_value::from(static_cast<int32_t>(node.as_integer()->get()));
      }
      if (const toml::array* arr = node.as_array(); arr != nullptr && arr->size() >= 2 && arr->size() <= 4) {
        glm::vec4 v(0.f);
        for (size_t i = 0; i < arr->size(); ++i) {
          const toml::node& e = (*arr)[i];
          if (e.is_floating_point()) {
            v[static_cast<glm::length_t>(i)] = static_cast<float>(e.as_floating_point()->get());
          } else if (e.is_integer()) {
            v[static_cast<glm::length_t>(i)] = static_cast<float>(e.as_integer()->get());
          } else {
            return std::nullopt;
          }
        }
        switch (arr->size()) {
          case 2: return material_value::from(glm::vec2(v));
          case 3: return material_value::from(glm::vec3(v));
          default: return material_value::from(v);
        }
      }
      return std::nullopt;
    }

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

    /// a key TOML takes bare is written bare
    std::string toml_key(const std::string_view name) {
      const bool bare = !name.empty() && std::ranges::all_of(name, [](const char c) -> bool { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-'; });
      return bare ? std::string{ name } : std::format("\"{}\"", name);
    }

    std::string toml_text(const std::string_view text) {
      std::string quoted = "\"";
      for (const char c : text) {
        if (c == '\\' || c == '"') {
          quoted += '\\';
        }
        quoted += c;
      }
      return quoted + "\"";
    }

  }  // namespace

  bool same_material_values(const material& a, const material& b) {
    if (a.params.size() != b.params.size()) {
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

  std::string material_toml_text(const material& mat, std::span<const std::string> first) {
    std::string text = std::format("asset-type = \"material\"\nname = {}\n", toml_text(mat.name));

    const ostd::vector<std::string> params = material_param_order(mat, first);
    if (!params.empty()) {
      text += "\n[params]\n";
      for (const std::string& name : params) {
        text += std::format("{} = {}\n", toml_key(name), material_value_text(mat.params.at(FNV(name))));
      }
    }

    const ostd::vector<std::string> textures = material_texture_order(mat);
    if (!textures.empty()) {
      text += "\n[textures]\n";
      for (const std::string& name : textures) {
        text += std::format("{} = {}\n", toml_key(name), toml_text(mat.texture_paths.at(FNV(name))));
      }
    }
    return text;
  }

  void set_material_declarations_reader(const material_declarations_reader reader) {
    declarations_reader = reader;
  }

  material_parse_result read_material_file(const filepath& path) {
    const filepath extension = path.extension();
    if (extension == ".omat" || extension == ".toml") {
      return parse_material_toml(path);
    }
    if (declarations_reader == nullptr) {
      return { .error = std::format("'{}' is not a TOML material, and nothing that reads a file of declarations has been started", path.string()) };
    }
    return declarations_reader(path);
  }

  material_parse_result parse_material_toml(const filepath& path) {
    PROFILE_SECTION("parse_material_toml");
    material_parse_result result;

    toml::table table;
    try {
      table = toml::parse_file(path.string());
    } catch (const std::exception& e) {
      result.error = std::format("failed to parse material '{}': {}", path.string(), e.what());
      return result;
    } catch (...) {
      result.error = std::format("failed to parse material '{}': unknown error", path.string());
      return result;
    }

    material mat;
    if (const auto name = table.at_path("name"); name && name.is_string()) {
      mat.name = name.as_string()->get();
    } else {
      mat.name = path.stem().string();
    }

    if (const auto params = table.at_path("params"); params) {
      const toml::table* param_table = params.as_table();
      if (param_table == nullptr) {
        result.error = std::format("material '{}': [params] is not a table", path.string());
        return result;
      }
      for (const auto& [key, node] : *param_table) {
        const opt<material_value> value = value_from_node(node);
        if (!value.has_value()) {
          result.warnings.push_back(std::format("material '{}': param '{}' has an unsupported value shape (expected float, int, bool, or [f,f]/[f,f,f]/[f,f,f,f]); ignored",
                                                path.string(), key.str()));
          continue;
        }
        const natural_t hash = FNV(key.str());
        mat.params[hash] = *value;
        mat.param_names[hash] = std::string{ key.str() };
      }
    }

    if (const auto textures = table.at_path("textures"); textures) {
      const toml::table* texture_table = textures.as_table();
      if (texture_table == nullptr) {
        result.error = std::format("material '{}': [textures] is not a table", path.string());
        return result;
      }
      for (const auto& [key, node] : *texture_table) {
        if (!node.is_string()) {
          result.warnings.push_back(std::format("material '{}': texture slot '{}' is not a path string; ignored", path.string(), key.str()));
          continue;
        }
        mat.texture_paths[FNV(key.str())] = node.as_string()->get();
        mat.texture_names[FNV(key.str())] = std::string{ key.str() };
      }
    }

    result.mat = std::move(mat);
    return result;
  }

}  // namespace other
