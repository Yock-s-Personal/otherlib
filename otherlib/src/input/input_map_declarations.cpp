/**
 * \file input/input_map_declarations.cpp
 **/
#include "input/input_map_declarations.hpp"

#include <fstream>
#include <sstream>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "render/pipeline_declarations.hpp"
#include "vm/devices/input_device.hpp"

namespace other {
  namespace {

    constexpr std::string_view kMapKind = "input-map";

    /// everything wrong with one map, said together: a map with three faults is not mended
    ///  one run at a time
    struct decoding {
      ostd::vector<std::string> errors;

      template <typename... Args>
      void fail(std::format_string<Args...> format, Args&&... args) {
        errors.push_back(std::format(format, std::forward<Args>(args)...));
      }
    };

    const asset_value* value_of(const footprint_node& node, const std::string_view field, const asset_value_kind kind) {
      const footprint_field* found = node.field(asset_hash(field));
      return found != nullptr && found->value.kind == kind ? &found->value : nullptr;
    }

    opt<float> number_of(const footprint_node& node, const std::string_view field) {
      const footprint_field* found = node.field(asset_hash(field));
      if (found == nullptr) {
        return std::nullopt;
      }
      if (found->value.kind == ASSET_VALUE_DECIMAL) {
        return static_cast<float>(found->value.decimal);
      }
      return found->value.kind == ASSET_VALUE_INTEGER ? opt<float>{ static_cast<float>(found->value.integer) } : std::nullopt;
    }

    /// the number scripts have for a word of one of the input device's enums: a map names
    ///  a key as a script does, and there is one list of them
    opt<uint64_t> named(const std::string_view enum_name, const std::string_view word) {
      static const input_device device;
      for (const enum_descriptor& listed : device.enums()) {
        if (listed.name != enum_name) {
          continue;
        }
        const auto found = std::ranges::find(listed.values, word, &enum_value_descriptor::name);
        return found != listed.values.end() ? opt<uint64_t>{ found->value } : std::nullopt;
      }
      return std::nullopt;
    }

    /// the words of a field that is one word, a list of them, or both under two names
    /// ('key' and 'keys')
    ostd::vector<std::string> words_of(const footprint_node& node, const std::string_view one, const std::string_view several) {
      ostd::vector<std::string> words;
      if (const asset_value* single = value_of(node, one, ASSET_VALUE_WORD); single != nullptr) {
        words.push_back(single->text);
      }
      if (const asset_value* list = value_of(node, several, ASSET_VALUE_LIST); list != nullptr) {
        for (const asset_value& item : list->items) {
          if (item.kind == ASSET_VALUE_WORD) {
            words.push_back(item.text);
          }
        }
      }
      return words;
    }

    opt<key_code> key_of(const std::string_view word, const std::string_view owner, decoding& state) {
      const opt<uint64_t> number = named("Key", word);
      if (!number.has_value()) {
        state.fail("{}: '{}' is not a key", owner, word);
        return std::nullopt;
      }
      return static_cast<key_code>(*number);
    }

    void read_action(const footprint_node& declared, input_context& into, decoding& state) {
      const std::string owner = std::format("action '{}' of context '{}'", declared.name, into.name);
      const size_t faults_before = state.errors.size();
      if (declared.name.empty()) {
        state.fail("an action of context '{}' has no name", into.name);
        return;
      }
      if (into.find_action(FNV(declared.name)) != nullptr) {
        state.fail("{} is declared twice", owner);
        return;
      }

      const asset_value* kind_word = value_of(declared, "type", ASSET_VALUE_WORD);
      const opt<uint64_t> kind_number = named("ActionKind", kind_word != nullptr ? std::string_view{ kind_word->text } : std::string_view{ "DIGITAL" });
      if (!kind_number.has_value()) {
        state.fail("{}: '{}' is not a kind of action", owner, kind_word->text);
        return;
      }
      const action_value_type kind = static_cast<action_value_type>(*kind_number);

      const ostd::vector<std::string> keys = words_of(declared, "key", "keys");
      const ostd::vector<std::string> buttons = words_of(declared, "button", "buttons");
      const asset_value* mouse = value_of(declared, "mouse", ASSET_VALUE_WORD);
      const asset_value* stick = value_of(declared, "stick", ASSET_VALUE_WORD);
      const asset_value* trigger = value_of(declared, "trigger", ASSET_VALUE_WORD);

      input_action action{ declared.name, kind };
      switch (kind) {
        case action_value_type::DIGITAL:
          for (const std::string& word : keys) {
            if (const opt<key_code> key = key_of(word, owner, state); key.has_value()) {
              action.bind_key(*key);
            }
          }
          if (stick != nullptr) {
            state.fail("{}: a stick is for an AXIS or an AXIS_2D action; a DIGITAL one takes keys, buttons, a mouse button and a trigger", owner);
          }
          break;
        case action_value_type::AXIS_1D:
          if (value_of(declared, "key", ASSET_VALUE_WORD) != nullptr || (!keys.empty() && keys.size() != 2)) {
            state.fail("{}: an AXIS action's keys are two, 'keys = [lesser, greater]'", owner);
            break;
          }
          for (size_t i = 0; i < keys.size(); ++i) {
            if (const opt<key_code> key = key_of(keys[i], owner, state); key.has_value()) {
              action.bind_key(*key, modifier_flags::NONE, i == 0 ? -1.f : 1.f);
            }
          }
          break;
        case action_value_type::AXIS_2D: {
          if (value_of(declared, "key", ASSET_VALUE_WORD) != nullptr || (!keys.empty() && keys.size() != 4)) {
            state.fail("{}: an AXIS_2D action's keys are four, 'keys = [up, left, down, right]'", owner);
            break;
          }
          /// of a 2D value, 0 is to the right and 1 is up
          constexpr float kScale[] = { 1.f, -1.f, -1.f, 1.f };
          constexpr uint8_t kPart[] = { 1, 0, 1, 0 };
          for (size_t i = 0; i < keys.size(); ++i) {
            if (const opt<key_code> key = key_of(keys[i], owner, state); key.has_value()) {
              action.bind_key(*key, modifier_flags::NONE, kScale[i], kPart[i]);
            }
          }
        } break;

        default:
          state.fail("{}: a kind of action the input system has none of", owner);
          return;
      }

      if (kind != action_value_type::DIGITAL && (mouse != nullptr || !buttons.empty())) {
        state.fail("{}: buttons are for a DIGITAL action; an axis takes keys, a stick or a trigger", owner);
      }
      if (kind == action_value_type::DIGITAL) {
        if (mouse != nullptr) {
          if (const opt<uint64_t> button = named("MouseButton", mouse->text); button.has_value()) {
            action.bind_mouse_button(static_cast<mouse_button>(*button));
          } else {
            state.fail("{}: '{}' is not a mouse button", owner, mouse->text);
          }
        }
        for (const std::string& word : buttons) {
          if (const opt<uint64_t> button = named("GamepadButton", word); button.has_value()) {
            action.bind_gamepad_button(static_cast<gamepad_button>(*button));
          } else {
            state.fail("{}: '{}' is not a gamepad button", owner, word);
          }
        }
      }

      if (stick != nullptr && kind != action_value_type::DIGITAL) {
        const opt<uint64_t> side = named("Stick", stick->text);
        if (!side.has_value()) {
          state.fail("{}: a stick is LEFT or RIGHT, not '{}'", owner, stick->text);
        } else {
          const bool right = *side != 0;
          action.bind_gamepad_axis(right ? gamepad_axis::RIGHT_STICK_X : gamepad_axis::LEFT_STICK_X, 0.5f, 1.f, 0);
          if (kind == action_value_type::AXIS_2D) {
            /// a stick pushed away reads below zero, and up is above it
            action.bind_gamepad_axis(right ? gamepad_axis::RIGHT_STICK_Y : gamepad_axis::LEFT_STICK_Y, 0.5f, -1.f, 1);
          }
        }
      }
      if (trigger != nullptr) {
        const opt<uint64_t> side = named("Stick", trigger->text);
        if (!side.has_value()) {
          state.fail("{}: a trigger is LEFT or RIGHT, not '{}'", owner, trigger->text);
        } else if (kind == action_value_type::AXIS_2D) {
          state.fail("{}: a trigger gives one value, and an AXIS_2D action takes keys or a stick", owner);
        } else {
          action.bind_gamepad_axis(*side != 0 ? gamepad_axis::RIGHT_TRIGGER : gamepad_axis::LEFT_TRIGGER, 0.5f, 1.f, 0);
        }
      }

      if (action.bindings.empty() && state.errors.size() == faults_before) {
        state.fail("{} has nothing bound to it", owner);
      }
      into.actions.push_back(std::move(action));
    }

    /// whether a file's own words declare an input map: a line outside every brace that
    ///  begins with the kind's name
    bool declares_input_map(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      if (!file.is_open()) {
        return false;
      }
      int32_t depth = 0;
      std::string line;
      while (std::getline(file, line)) {
        std::string_view rest = line;
        if (const size_t comment = rest.find('#'); comment != std::string_view::npos) {
          rest = rest.substr(0, comment);
        }
        const size_t first = rest.find_first_not_of(" \t\r");
        if (first != std::string_view::npos && depth == 0) {
          const std::string_view words = rest.substr(first);
          if (words.substr(0, words.find_first_of(" \t{")) == kMapKind) {
            return true;
          }
        }
        for (const char c : rest) {
          if (c == '{') {
            ++depth;
          } else if (c == '}') {
            --depth;
          }
        }
      }
      return false;
    }

  }  // namespace

  opt<declared_input_map> input_map_from_footprint(const footprint_node& footprint, const filepath& source, ostd::vector<std::string>* faults) {
    PROFILE_SECTION("input_map_from_footprint");
    if (footprint.kind != asset_hash(kMapKind)) {
      CORE_LOG_ERROR("[INPUT] : '{}' was read as an input map and is none", source.string());
      return std::nullopt;
    }

    decoding state;
    declared_input_map read;
    read.map.name = footprint.name;
    read.stick_dead_zone = number_of(footprint, "stick-dead-zone");
    read.trigger_dead_zone = number_of(footprint, "trigger-dead-zone");
    for (const opt<float>& zone : { read.stick_dead_zone, read.trigger_dead_zone }) {
      if (zone.has_value() && !(*zone >= 0.f && *zone <= 0.95f)) {
        state.fail("a dead zone is 0 to 0.95, not {}", *zone);
      }
    }

    const uint64_t context_kind = asset_hash("context");
    const uint64_t action_kind = asset_hash("action");
    for (const footprint_node& declared : footprint.parts) {
      if (declared.kind != context_kind) {
        continue;
      }
      if (declared.name.empty()) {
        state.fail("a context has no name");
        continue;
      }
      if (read.map.find_context(declared.name) != nullptr) {
        state.fail("context '{}' is declared twice", declared.name);
        continue;
      }
      const asset_value* transparent = value_of(declared, "transparent", ASSET_VALUE_BOOL);
      input_context& context = read.map.add_context(declared.name, transparent == nullptr || transparent->integer != 0);
      const asset_value* active = value_of(declared, "active", ASSET_VALUE_BOOL);
      context.starts_active = active != nullptr && active->integer != 0;
      for (const footprint_node& part : declared.parts) {
        if (part.kind == action_kind) {
          read_action(part, context, state);
        }
      }
    }
    if (read.map.contexts.empty() && state.errors.empty()) {
      state.fail("it has no context, and an action is in one");
    }

    if (!state.errors.empty()) {
      CORE_LOG_ERROR("[INPUT] : the input map '{}' of '{}' is not used. {} wrong with it:", footprint.name, source.string(), state.errors.size());
      for (const std::string& error : state.errors) {
        CORE_LOG_ERROR("[INPUT] :   {}", error);
        if (faults != nullptr) {
          faults->push_back(error);
        }
      }
      return std::nullopt;
    }
    return read;
  }

  ostd::vector<declared_input_map> read_input_map_declarations(const filepath& path, ostd::vector<std::string>* faults) {
    PROFILE_SECTION("read_input_map_declarations");
    ostd::vector<declared_input_map> maps;
    const opt<ostd::vector<asset_node>> assets = read_declared_assets(path);
    if (!assets.has_value()) {
      CORE_LOG_ERROR("[INPUT] : '{}' could not be read as a file of declarations; the errors are above", path.string());
      return maps;
    }
    for (const asset_node& asset : *assets) {
      if (asset.kind != kMapKind) {
        continue;
      }
      /// through the bytes a linked program would carry, as a pipeline and a material are read
      if (const opt<std::string> refusal = asset_footprint_refusal(asset); refusal.has_value()) {
        CORE_LOG_ERROR("[INPUT] : '{}': {}", path.string(), *refusal);
        if (faults != nullptr) {
          faults->push_back(*refusal);
        }
        continue;
      }
      const ostd::vector<uint8_t> bytes = asset_footprint(asset);
      const opt<footprint_node> footprint = read_asset_footprint(bytes);
      OTHER_ASSERT(footprint.has_value(), "A footprint that was just written could not be read: {}", path.string());
      if (opt<declared_input_map> map = input_map_from_footprint(*footprint, path, faults); map.has_value()) {
        maps.push_back(std::move(*map));
      }
    }
    return maps;
  }

  ostd::vector<filepath> find_input_map_files(const filepath& folder) {
    PROFILE_SECTION("find_input_map_files");
    ostd::vector<filepath> found;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator entry(folder, std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && entry != end; entry.increment(ec)) {
      /// what a build leaves behind is not the project's own, nor are the packages made inside it
      if (entry->is_directory(ec)) {
        const std::string name = entry->path().filename().string();
        if (name == "bin" || name == "obj" || (!name.empty() && name.front() == '.') || (entry.depth() == 0 && name == "packages")) {
          entry.disable_recursion_pending();
        }
        continue;
      }
      if (entry->is_regular_file(ec) && entry->path().extension() == ".oass" && declares_input_map(entry->path())) {
        found.push_back(entry->path());
      }
    }
    std::ranges::sort(found, {}, [](const filepath& path) -> std::string { return path.generic_string(); });
    return found;
  }

}  // namespace other
