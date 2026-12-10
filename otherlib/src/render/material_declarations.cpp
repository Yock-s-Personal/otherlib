/**
 * \file render/material_declarations.cpp
 **/
#include "render/material_declarations.hpp"

#include <cstring>
#include <fstream>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "render/pipeline_declarations.hpp"

namespace other {
  namespace {

    /// the fields the engine's material struct has. a footprint holds the hash of a field's
    ///  name, so these are the names the engine can give back; any other parameter of a
    ///  layout is written 'set name value', which keeps the name
    constexpr std::string_view kFields[] = { "base_color", "emissive_color", "roughness", "metalness", "alpha_mode", "alpha_cutoff", "two_sided", "unlit" };
    constexpr std::string_view kAlphaMode = "alpha_mode";
    constexpr std::string_view kSurface = "surface";

    std::string escaped_path(const std::string_view path) {
      std::string text;
      for (const char c : path) {
        if (c == '\\' || c == '"') {
          text += '\\';
        }
        text += c;
      }
      return text;
    }

    bool is_number(const asset_value& value) {
      return value.kind == ASSET_VALUE_INTEGER || value.kind == ASSET_VALUE_DECIMAL;
    }

    /// a float, a whole number, true or false, or two to four numbers
    opt<material_value> value_from(const asset_value& given) {
      switch (given.kind) {
        case ASSET_VALUE_DECIMAL: return material_value::from(static_cast<float>(given.decimal));
        case ASSET_VALUE_INTEGER: return material_value::from(static_cast<int32_t>(given.integer));
        case ASSET_VALUE_BOOL: return material_value::from(given.integer != 0);
        case ASSET_VALUE_LIST: {
          if (given.items.size() < 2 || given.items.size() > 4 || !std::ranges::all_of(given.items, is_number)) {
            return std::nullopt;
          }
          glm::vec4 numbers{ 0.f };
          for (size_t i = 0; i < given.items.size(); ++i) {
            const asset_value& item = given.items[i];
            numbers[static_cast<glm::length_t>(i)] = item.kind == ASSET_VALUE_DECIMAL ? static_cast<float>(item.decimal) : static_cast<float>(item.integer);
          }
          switch (given.items.size()) {
            case 2: return material_value::from(glm::vec2(numbers));
            case 3: return material_value::from(glm::vec3(numbers));
            default: return material_value::from(numbers);
          }
        }

        default: return std::nullopt;
      }
    }

  }  // namespace

  material_parse_result material_from_footprint(const footprint_node& footprint, const filepath& source) {
    PROFILE_SECTION("material_from_footprint");
    material_parse_result result;
    if (footprint.kind != asset_hash("material")) {
      result.error = std::format("the asset '{}' of '{}' is not a material", footprint.name, source.string());
      return result;
    }

    material made;
    made.name = footprint.name.empty() ? source.stem().string() : footprint.name;
    const auto give = [&](const std::string_view name, const asset_value& given) -> void {
      /// the one parameter a file has words for: the engine keeps which of them it is
      if (name == kAlphaMode && given.kind == ASSET_VALUE_WORD) {
        const auto word = std::ranges::find(kAlphaModeWords, std::string_view{ given.text });
        if (word == std::end(kAlphaModeWords)) {
          result.warnings.push_back(std::format("material '{}': '{}' is not an alpha mode (auto, opaque, cutout, blend); ignored", source.string(), given.text));
          return;
        }
        const natural_t hash = FNV(name);
        made.params[hash] = material_value::from(static_cast<int32_t>(word - std::begin(kAlphaModeWords)));
        made.param_names[hash] = std::string{ name };
        return;
      }
      const opt<material_value> value = value_from(given);
      if (!value.has_value()) {
        result.warnings.push_back(
          std::format("material '{}': param '{}' has an unsupported value shape (expected a number, true or false, or two to four numbers); ignored", source.string(), name));
        return;
      }
      const natural_t hash = FNV(name);
      made.params[hash] = *value;
      made.param_names[hash] = std::string{ name };
    };

    for (const footprint_field& field : footprint.fields) {
      if (field.name == asset_hash(kSurface)) {
        if (field.value.kind == ASSET_VALUE_TEXT) {
          made.surface_path = field.value.text;
        } else {
          result.warnings.push_back(std::format("material '{}': its surface is not the path of a file; ignored", source.string()));
        }
        continue;
      }
      const auto name = std::ranges::find(kFields, field.name, [](const std::string_view known) { return asset_hash(known); });
      if (name == std::end(kFields)) {
        result.warnings.push_back(std::format("material '{}': it has a field the engine has no name for; a parameter that is not one of the material struct's is written 'set name value'; ignored", source.string()));
        continue;
      }
      give(*name, field.value);
    }
    for (const footprint_node& part : footprint.parts) {
      if (part.kind == asset_hash("set")) {
        const footprint_field* given = part.field(asset_hash("value"));
        if (given != nullptr && !part.name.empty()) {
          give(part.name, given->value);
        }
      } else if (part.kind == asset_hash("map")) {
        const footprint_field* file = part.field(asset_hash("file"));
        if (file == nullptr || file->value.kind != ASSET_VALUE_TEXT || part.name.empty()) {
          result.warnings.push_back(std::format("material '{}': texture slot '{}' is not a path; ignored", source.string(), part.name));
          continue;
        }
        made.texture_paths[FNV(part.name)] = file->value.text;
        made.texture_names[FNV(part.name)] = part.name;
      }
    }

    result.mat = std::move(made);
    return result;
  }

  std::string material_declaration_text(const material& mat, std::span<const std::string> first) {
    std::string text = std::format("material {} {{\n", mat.name);
    if (!mat.surface_path.empty()) {
      text += std::format("  {} = \"{}\"\n", kSurface, escaped_path(mat.surface_path));
    }
    /// the struct's own fields are written as fields, and any other parameter as a 'set'
    const ostd::vector<std::string> params = material_param_order(mat, first);
    for (const std::string& name : params) {
      if (!std::ranges::contains(kFields, std::string_view{ name })) {
        continue;
      }
      const material_value& value = mat.params.at(FNV(name));
      if (name == kAlphaMode && value.value_kind == material_value::kind::I32) {
        int32_t mode = 0;
        std::memcpy(&mode, &value.data.x, sizeof(mode));
        if (mode >= 0 && mode < static_cast<int32_t>(std::size(kAlphaModeWords))) {
          text += std::format("  {} = {}\n", name, kAlphaModeWords[mode]);
          continue;
        }
      }
      text += std::format("  {} = {}\n", name, material_value_text(value));
    }
    for (const std::string& name : params) {
      if (!std::ranges::contains(kFields, std::string_view{ name })) {
        text += std::format("  set {} {}\n", name, material_value_text(mat.params.at(FNV(name))));
      }
    }
    for (const std::string& name : material_texture_order(mat)) {
      text += std::format("  map {} \"{}\"\n", name, escaped_path(mat.texture_paths.at(FNV(name))));
    }
    return text + "}\n";
  }

  std::string write_material_file(const filepath& path, const material& mat, std::span<const std::string> first) {
    const std::string text = material_declaration_text(mat, first);
    std::ofstream file{ path, std::ios::binary | std::ios::trunc };
    if (!file.is_open()) {
      return std::format("'{}' could not be opened to be written.", path.generic_string());
    }
    file << text;
    file.close();
    return file.fail() ? std::format("'{}' could not be written.", path.generic_string()) : std::string{};
  }

  material_parse_result read_material_declarations(const filepath& path) {
    PROFILE_SECTION("read_material_declarations");
    const opt<ostd::vector<asset_node>> assets = read_declared_assets(path);
    if (!assets.has_value()) {
      return { .error = std::format("failed to read material '{}' as a file of declarations; the errors are in the log", path.string()) };
    }
    const auto declared = std::ranges::find(*assets, std::string{ "material" }, &asset_node::kind);
    if (declared == assets->end()) {
      return { .error = std::format("'{}' declares no material", path.string()) };
    }

    /// through the bytes a linked program carries, as a pipeline is read
    if (const opt<std::string> refusal = asset_footprint_refusal(*declared); refusal.has_value()) {
      return { .error = std::format("material '{}': {}", path.string(), *refusal) };
    }
    const ostd::vector<uint8_t> bytes = asset_footprint(*declared);
    const opt<footprint_node> footprint = read_asset_footprint(bytes);
    OTHER_ASSERT(footprint.has_value(), "A footprint that was just written could not be read: {}", path.string());
    material_parse_result result = material_from_footprint(*footprint, path);
    if (result.success()) {
      CORE_LOG_INFO("[RENDERING] : material '{}' read from its declaration in '{}': a footprint of {} bytes, hash {:016x}", result.mat->name, path.string(), bytes.size(),
                    asset_hash(std::span<const uint8_t>{ bytes }));
    }
    return result;
  }

}  // namespace other
