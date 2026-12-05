/**
 * \file services/animation_graph_editor_service.cpp
 **/
#include "services/animation_graph_editor_service.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>

#include "core/fnv.hpp"
#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "object/animation_component.hpp"
#include "scene/scene.hpp"

#include "render/animation_graph_declarations.hpp"

namespace other {
  namespace {

    constexpr size_t kMostSteps = 256;
    constexpr std::string_view kNotOpen = "No animation graph is open.";
    constexpr std::string_view kNoSuch = "The graph has no such thing: it changed since it was listed.";
    constexpr std::string_view kPlacesFolder = "animation-graphs";

    opt<std::string> text_of(const filepath& file) {
      std::ifstream in{ file, std::ios::binary };
      if (!in.is_open()) {
        return std::nullopt;
      }
      std::ostringstream text;
      text << in.rdbuf();
      return text.str();
    }

    bool write_text(const filepath& file, const std::string_view text) {
      std::ofstream out{ file, std::ios::binary | std::ios::trunc };
      if (!out.is_open()) {
        return false;
      }
      out << text;
      out.close();
      return !out.fail();
    }

    /// one file under two spellings is one file
    bool same_file(const filepath& a, const filepath& b) {
      std::error_code failed;
      return std::filesystem::equivalent(a, b, failed);
    }

    bool is_any(const std::string_view from) {
      return from.empty() || from == animation_graph_editor_service::kAnyState;
    }

    /// what a parameter of a kind can start at: a flag or a trigger is up or down
    float starting_value(const graph_parameter::value_kind kind, const float asked) {
      switch (kind) {
        case graph_parameter::WHOLE: return std::round(asked);
        case graph_parameter::FLAG:
        case graph_parameter::TRIGGER: return asked != 0.f ? 1.f : 0.f;
        default: return asked;
      }
    }

  }  // namespace

  int64_t animation_graph_editor_service::file_written_at(const filepath& file) {
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(file, ec);
    return ec ? 0 : static_cast<int64_t>(written.time_since_epoch().count());
  }

  void animation_graph_editor_service::changed() {
    ++changes;
    write_places();
  }

  void animation_graph_editor_service::forget_steps() {
    undone.clear();
    redone.clear();
    open_step.reset();
    places_before.reset();
  }

  filepath animation_graph_editor_service::places_file() const {
    if (!opened || !data_folder) {
      return {};
    }
    const filepath folder = data_folder();
    if (folder.empty()) {
      return {};
    }
    /// by where the graph is from the project, so that a project moved keeps its places
    std::error_code ec;
    filepath from_project = std::filesystem::relative(path, folder.parent_path(), ec);
    if (ec || from_project.empty() || *from_project.begin() == "..") {
      from_project = std::filesystem::absolute(path, ec);
    }
    std::string key = from_project.generic_string();
    std::ranges::transform(key, key.begin(), [](const unsigned char c) -> char { return static_cast<char>(std::tolower(c)); });
    return folder / kPlacesFolder / std::format("{}-{:016x}.toml", path.stem().string(), FNV(key));
  }

  void animation_graph_editor_service::read_places() {
    places = {};
    const filepath file = places_file();
    if (const opt<std::string> text = file.empty() ? std::nullopt : text_of(file); text.has_value()) {
      graph_layout_reading reading = read_graph_layout(*text);
      for (const std::string& problem : reading.problems) {
        CORE_LOG_WARN("[EDITOR] The animation graph's layout '{}': {}.", file.generic_string(), problem);
      }
      places = std::move(reading.layout);
    }
    written_places = places;
  }

  void animation_graph_editor_service::write_places() {
    if (!opened || places == written_places) {
      return;
    }
    written_places = places;
    const filepath file = places_file();
    if (file.empty()) {
      return;
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (!write_text(file, graph_layout_text(places))) {
      CORE_LOG_WARN("[EDITOR] The animation graph's layout '{}' cannot be written. It is kept until the graph is closed.", file.generic_string());
    }
  }

  std::string animation_graph_editor_service::open(const filepath& file) {
    PROFILE_SECTION("animation_graph_editor_service::open");
    animation_graph_parse_result read = read_animation_graph_declarations(file);
    if (!read.success()) {
      return read.error;
    }

    opened = true;
    path = file;
    saved = *read.graph;
    working = std::move(*read.graph);
    saved_at = written_at(file);
    disk_changed = false;
    forget_steps();
    read_places();
    read_preview();
    preview.end();
    played_made = false;
    previewing = false;
    ++changes;
    return {};
  }

  void animation_graph_editor_service::close() {
    if (!opened) {
      return;
    }
    opened = false;
    path.clear();
    saved = {};
    working = {};
    places = {};
    written_places = {};
    disk_changed = false;
    forget_steps();
    shown_model.clear();
    preview.end();
    played = {};
    played_from = {};
    played_made = false;
    playable = false;
    previewing = false;
    ++changes;
  }

  ostd::vector<std::string> animation_graph_editor_service::problems() const {
    if (!opened) {
      return {};
    }
    animation_graph tried = working;
    return tried.link();
  }

  std::string animation_graph_editor_service::change(const std::string_view step_name, const std::function<std::string()>& make) {
    if (!opened) {
      return std::string{ kNotOpen };
    }
    const bool alone = !open_step.has_value();
    if (alone) {
      begin_step(step_name);
    }
    std::string refusal = make();
    if (alone) {
      end_step();
    }
    if (refusal.empty()) {
      changed();
    }
    return refusal;
  }

  std::string animation_graph_editor_service::add_parameter(const std::string_view name, const graph_parameter::value_kind kind) {
    return change("Add Parameter", [&]() -> std::string {
      if (const opt<std::string> why = animation_graph_name_problem(name); why.has_value()) {
        return *why;
      }
      if (working.find_parameter(name) >= 0) {
        return std::format("There is a parameter '{}' already.", name);
      }
      working.parameters.push_back({ .name = std::string{ name }, .kind = kind });
      return {};
    });
  }

  std::string animation_graph_editor_service::remove_parameter(const size_t index) {
    return change("Remove Parameter", [&]() -> std::string {
      if (index >= working.parameters.size()) {
        return std::string{ kNoSuch };
      }
      const std::string& name = working.parameters[index].name;
      size_t conditions = 0;
      for (const graph_transition& transition : working.transitions) {
        conditions += static_cast<size_t>(std::ranges::count(transition.conditions, name, &graph_condition::parameter));
      }
      const size_t blends = static_cast<size_t>(std::ranges::count(working.states, name, &graph_state::blend_by));
      if (conditions + blends > 0) {
        return std::format("'{}' is read by {} condition(s) and {} blend(s): take it out of those first.", name, conditions, blends);
      }
      working.parameters.erase(working.parameters.begin() + static_cast<std::ptrdiff_t>(index));
      return {};
    });
  }

  std::string animation_graph_editor_service::rename_parameter(const size_t index, const std::string_view name) {
    return change("Rename Parameter", [&]() -> std::string {
      if (index >= working.parameters.size()) {
        return std::string{ kNoSuch };
      }
      const std::string was = working.parameters[index].name;
      if (was == name) {
        return {};
      }
      if (const opt<std::string> why = animation_graph_name_problem(name); why.has_value()) {
        return *why;
      }
      if (working.find_parameter(name) >= 0) {
        return std::format("There is a parameter '{}' already.", name);
      }
      working.parameters[index].name = name;
      for (graph_transition& transition : working.transitions) {
        for (graph_condition& condition : transition.conditions) {
          if (condition.parameter == was) {
            condition.parameter = name;
          }
        }
      }
      for (graph_state& state : working.states) {
        if (state.blend_by == was) {
          state.blend_by = name;
        }
      }
      return {};
    });
  }

  std::string animation_graph_editor_service::set_parameter(const size_t index, const graph_parameter::value_kind kind, const float starts_at) {
    return change("Change Parameter", [&]() -> std::string {
      if (index >= working.parameters.size()) {
        return std::string{ kNoSuch };
      }
      if (kind > graph_parameter::TRIGGER) {
        return "That is no kind of parameter.";
      }
      graph_parameter& parameter = working.parameters[index];
      parameter.kind = kind;
      parameter.starts_at = starting_value(kind, starts_at);
      for (graph_transition& transition : working.transitions) {
        for (graph_condition& condition : transition.conditions) {
          if (condition.parameter != parameter.name) {
            continue;
          }
          if (kind == graph_parameter::TRIGGER) {
            condition.how = graph_condition::TRIGGERED;
          } else if (condition.how == graph_condition::TRIGGERED) {
            condition.how = graph_condition::GREATER;
          }
        }
      }
      return {};
    });
  }

  std::string animation_graph_editor_service::add_state(const std::string_view name, const opt<glm::vec2> at) {
    return change("Add State", [&]() -> std::string {
      if (const opt<std::string> why = animation_graph_name_problem(name); why.has_value()) {
        return *why;
      }
      if (working.find_state(name) >= 0) {
        return std::format("There is a state '{}' already.", name);
      }
      working.states.push_back({ .name = std::string{ name } });
      if (working.find_state(working.entry) < 0) {
        working.entry = name;
      }
      if (at.has_value()) {
        places.place(name, *at);
      }
      return {};
    });
  }

  std::string animation_graph_editor_service::remove_state(const size_t index) {
    return change("Remove State", [&]() -> std::string {
      if (index >= working.states.size()) {
        return std::string{ kNoSuch };
      }
      if (working.states.size() == 1) {
        return "A graph keeps at least one state.";
      }
      const std::string name = working.states[index].name;
      std::erase_if(working.transitions, [&name](const graph_transition& transition) -> bool { return transition.from == name || transition.to == name; });
      working.states.erase(working.states.begin() + static_cast<std::ptrdiff_t>(index));
      if (working.entry == name) {
        working.entry = working.states.front().name;
      }
      return {};
    });
  }

  std::string animation_graph_editor_service::rename_state(const size_t index, const std::string_view name) {
    return change("Rename State", [&]() -> std::string {
      if (index >= working.states.size()) {
        return std::string{ kNoSuch };
      }
      const std::string was = working.states[index].name;
      if (was == name) {
        return {};
      }
      if (const opt<std::string> why = animation_graph_name_problem(name); why.has_value()) {
        return *why;
      }
      if (working.find_state(name) >= 0) {
        return std::format("There is a state '{}' already.", name);
      }
      working.states[index].name = name;
      for (graph_transition& transition : working.transitions) {
        if (transition.from == was) {
          transition.from = name;
        }
        if (transition.to == was) {
          transition.to = name;
        }
      }
      if (working.entry == was) {
        working.entry = name;
      }
      places.rename(was, name);
      return {};
    });
  }

  std::string animation_graph_editor_service::set_state(const size_t index, const float speed, const bool looping) {
    return change("Change State", [&]() -> std::string {
      if (index >= working.states.size()) {
        return std::string{ kNoSuch };
      }
      working.states[index].speed = speed;
      working.states[index].looping = looping;
      return {};
    });
  }

  std::string animation_graph_editor_service::set_clip(const size_t state, const int32_t blend_clip, const std::string_view name, const std::string_view clip_path) {
    return change("Change Clip", [&]() -> std::string {
      if (state >= working.states.size() || (blend_clip >= 0 && static_cast<size_t>(blend_clip) >= working.states[state].blend.size())) {
        return std::string{ kNoSuch };
      }
      graph_clip& clip = blend_clip < 0 ? working.states[state].clip : working.states[state].blend[blend_clip].clip;
      /// as a file says it: a clip in a file of its own is its path, and one in the model its name
      clip = { .name = clip_path.empty() ? std::string{ name } : std::string{}, .path = std::string{ clip_path } };
      return {};
    });
  }

  std::string animation_graph_editor_service::set_blend_by(const size_t state, const std::string_view parameter) {
    return change("Change Motion", [&]() -> std::string {
      if (state >= working.states.size()) {
        return std::string{ kNoSuch };
      }
      if (!parameter.empty()) {
        const int32_t found = working.find_parameter(parameter);
        if (found < 0) {
          return std::format("'{}' is not a parameter of the graph.", parameter);
        }
        if (const graph_parameter::value_kind kind = working.parameters[found].kind; kind != graph_parameter::NUMBER && kind != graph_parameter::WHOLE) {
          return std::format("'{}' is not a number: clips are mixed along a number.", parameter);
        }
      }
      graph_state& changed_state = working.states[state];
      changed_state.blend_by = parameter;
      /// a blend with no clips is wrong: it begins with one, the state's own
      if (!parameter.empty() && changed_state.blend.empty()) {
        changed_state.blend.push_back({ .clip = changed_state.clip });
      }
      return {};
    });
  }

  std::string animation_graph_editor_service::add_blend_clip(const size_t state) {
    return change("Add Clip to Blend", [&]() -> std::string {
      if (state >= working.states.size()) {
        return std::string{ kNoSuch };
      }
      ostd::vector<graph_blend_clip>& blend = working.states[state].blend;
      float last = -1.f;
      for (const graph_blend_clip& blended : blend) {
        last = std::max(last, blended.at);
      }
      blend.push_back({ .at = last + 1.f });
      return {};
    });
  }

  std::string animation_graph_editor_service::remove_blend_clip(const size_t state, const size_t index) {
    return change("Remove Clip from Blend", [&]() -> std::string {
      if (state >= working.states.size() || index >= working.states[state].blend.size()) {
        return std::string{ kNoSuch };
      }
      ostd::vector<graph_blend_clip>& blend = working.states[state].blend;
      blend.erase(blend.begin() + static_cast<std::ptrdiff_t>(index));
      return {};
    });
  }

  std::string animation_graph_editor_service::set_blend_at(const size_t state, const size_t index, const float at) {
    return change("Change Blend", [&]() -> std::string {
      if (state >= working.states.size() || index >= working.states[state].blend.size()) {
        return std::string{ kNoSuch };
      }
      working.states[state].blend[index].at = at;
      return {};
    });
  }

  std::string animation_graph_editor_service::set_entry(const size_t state) {
    return change("Change Entry State", [&]() -> std::string {
      if (state >= working.states.size()) {
        return std::string{ kNoSuch };
      }
      working.entry = working.states[state].name;
      return {};
    });
  }

  std::string animation_graph_editor_service::add_transition(const std::string_view from, const std::string_view to) {
    return change("Add Transition", [&]() -> std::string {
      if (!is_any(from) && working.find_state(from) < 0) {
        return std::format("'{}' is not a state of the graph.", from);
      }
      if (working.find_state(to) < 0) {
        return std::format("'{}' is not a state of the graph.", to);
      }
      working.transitions.push_back({ .from = is_any(from) ? std::string{} : std::string{ from }, .to = std::string{ to } });
      return {};
    });
  }

  std::string animation_graph_editor_service::remove_transition(const size_t index) {
    return change("Remove Transition", [&]() -> std::string {
      if (index >= working.transitions.size()) {
        return std::string{ kNoSuch };
      }
      working.transitions.erase(working.transitions.begin() + static_cast<std::ptrdiff_t>(index));
      return {};
    });
  }

  std::string animation_graph_editor_service::remove_link(const std::string_view from, const std::string_view to) {
    return change("Remove Transitions", [&]() -> std::string {
      const std::string_view left = is_any(from) ? std::string_view{} : from;
      std::erase_if(working.transitions, [&](const graph_transition& transition) -> bool { return transition.from == left && transition.to == to; });
      return {};
    });
  }

  std::string animation_graph_editor_service::move_transition(const size_t index, const int32_t by) {
    return change("Reorder Transitions", [&]() -> std::string {
      if (index >= working.transitions.size()) {
        return std::string{ kNoSuch };
      }
      const int64_t last = static_cast<int64_t>(working.transitions.size()) - 1;
      const size_t to = static_cast<size_t>(std::clamp<int64_t>(static_cast<int64_t>(index) + by, 0, last));
      if (to == index) {
        return {};
      }
      graph_transition moved = std::move(working.transitions[index]);
      working.transitions.erase(working.transitions.begin() + static_cast<std::ptrdiff_t>(index));
      working.transitions.insert(working.transitions.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
      return {};
    });
  }

  std::string animation_graph_editor_service::set_transition(const size_t index, const float exit_time, const float length) {
    return change("Change Transition", [&]() -> std::string {
      if (index >= working.transitions.size()) {
        return std::string{ kNoSuch };
      }
      working.transitions[index].exit_time = std::clamp(exit_time, 0.f, 1.f);
      working.transitions[index].length = std::max(0.f, length);
      return {};
    });
  }

  std::string animation_graph_editor_service::add_condition(const size_t transition) {
    return change("Add Condition", [&]() -> std::string {
      if (transition >= working.transitions.size()) {
        return std::string{ kNoSuch };
      }
      if (working.parameters.empty()) {
        return "The graph has no parameters for a condition to read: add one first.";
      }
      const graph_parameter& first = working.parameters.front();
      working.transitions[transition].conditions.push_back(
        { .parameter = first.name, .how = first.kind == graph_parameter::TRIGGER ? graph_condition::TRIGGERED : graph_condition::GREATER });
      return {};
    });
  }

  std::string animation_graph_editor_service::remove_condition(const size_t transition, const size_t index) {
    return change("Remove Condition", [&]() -> std::string {
      if (transition >= working.transitions.size() || index >= working.transitions[transition].conditions.size()) {
        return std::string{ kNoSuch };
      }
      ostd::vector<graph_condition>& conditions = working.transitions[transition].conditions;
      conditions.erase(conditions.begin() + static_cast<std::ptrdiff_t>(index));
      return {};
    });
  }

  std::string animation_graph_editor_service::set_condition(const size_t transition, const size_t index, const std::string_view parameter, const graph_condition::compare how, const float value) {
    return change("Change Condition", [&]() -> std::string {
      if (transition >= working.transitions.size() || index >= working.transitions[transition].conditions.size()) {
        return std::string{ kNoSuch };
      }
      const int32_t found = working.find_parameter(parameter);
      if (found < 0) {
        return std::format("'{}' is not a parameter of the graph.", parameter);
      }
      if (how > graph_condition::TRIGGERED) {
        return "That is no way to compare.";
      }
      const bool is_trigger = working.parameters[found].kind == graph_parameter::TRIGGER;
      graph_condition& condition = working.transitions[transition].conditions[index];
      condition.parameter = parameter;
      condition.how = is_trigger ? graph_condition::TRIGGERED : how == graph_condition::TRIGGERED ? graph_condition::GREATER :
                                                                                                    how;
      condition.value = is_trigger ? 0.f : value;
      return {};
    });
  }

  void animation_graph_editor_service::begin_step(const std::string_view name) {
    if (!opened || open_step.has_value()) {
      return;
    }
    open_step = step{ .name = std::string{ name }, .before = working, .places = places };
  }

  void animation_graph_editor_service::end_step() {
    if (!open_step.has_value()) {
      return;
    }
    /// a step in which nothing changed is no step
    if (!same_animation_graph(open_step->before, working) || !(open_step->places == places)) {
      undone.push_back(std::move(*open_step));
      if (undone.size() > kMostSteps) {
        undone.erase(undone.begin());
      }
      redone.clear();
      ++changes;
    }
    open_step.reset();
  }

  void animation_graph_editor_service::undo() {
    if (undone.empty() || open_step.has_value()) {
      return;
    }
    step back = std::move(undone.back());
    undone.pop_back();
    redone.push_back({ .name = back.name, .before = std::move(working), .places = std::move(places) });
    working = std::move(back.before);
    places = std::move(back.places);
    changed();
  }

  void animation_graph_editor_service::redo() {
    if (redone.empty() || open_step.has_value()) {
      return;
    }
    step forward = std::move(redone.back());
    redone.pop_back();
    undone.push_back({ .name = forward.name, .before = std::move(working), .places = std::move(places) });
    working = std::move(forward.before);
    places = std::move(forward.places);
    changed();
  }

  std::string animation_graph_editor_service::save() {
    PROFILE_SECTION("animation_graph_editor_service::save");
    if (!opened) {
      return std::string{ kNotOpen };
    }
    end_step();
    if (const ostd::vector<std::string> wrong = problems(); !wrong.empty()) {
      return std::format("It is not saved while something is wrong with it: {}.", wrong.front());
    }
    if (std::string refusal = write_animation_graph_file(path, working); !refusal.empty()) {
      return refusal;
    }
    /// the copy is what the file now holds, as the engine reads it: a blend's clips in
    ///  their order, and nothing a file does not say
    animation_graph_parse_result written = read_animation_graph_declarations(path);
    if (!written.success()) {
      return std::format("It was written, and cannot be read back: {}", written.error);
    }
    working = std::move(*written.graph);
    saved = working;
    saved_at = written_at(path);
    disk_changed = false;
    ++changes;
    return {};
  }

  bool animation_graph_editor_service::check_disk() {
    if (!opened) {
      return false;
    }
    const int64_t now = written_at(path);
    if (now == saved_at) {
      return disk_changed;
    }
    saved_at = now;

    animation_graph_parse_result on_disk = read_animation_graph_declarations(path);
    if (!on_disk.success()) {
      /// half written, wrong, or gone: looked at again the next time
      saved_at = 0;
      return disk_changed;
    }
    if (same_animation_graph(*on_disk.graph, saved)) {
      return disk_changed;
    }
    if (dirty()) {
      disk_changed = true;
      ++changes;
      return true;
    }

    /// nothing of the editor's own to lose: it follows the file, and the steps that led
    ///  to what the file was are no longer steps from what it is
    saved = *on_disk.graph;
    working = std::move(*on_disk.graph);
    forget_steps();
    ++changes;
    return false;
  }

  std::string animation_graph_editor_service::reload() {
    if (!opened) {
      return std::string{ kNotOpen };
    }
    const filepath again = path;
    return open(again);
  }

  void animation_graph_editor_service::keep_copy() {
    if (disk_changed) {
      disk_changed = false;
      ++changes;
    }
  }

  std::string animation_graph_editor_service::create(const filepath& file) {
    PROFILE_SECTION("animation_graph_editor_service::create");
    animation_graph made;
    made.name = file.stem().string();
    if (const opt<std::string> why = animation_graph_name_problem(made.name); why.has_value()) {
      return *why;
    }
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
      return std::format("There is a '{}' there already.", file.filename().string());
    }
    /// a graph with no state is not read: it begins with one, its entry
    made.states.push_back({ .name = "idle" });
    made.entry = "idle";
    return write_animation_graph_file(file, made);
  }

  void animation_graph_editor_service::begin_places() {
    if (opened && !places_before.has_value()) {
      places_before = places;
    }
  }

  void animation_graph_editor_service::set_place(const std::string_view node, const glm::vec2& position) {
    if (opened) {
      places.place(node, position);
    }
  }

  void animation_graph_editor_service::end_places(const std::string_view step_name, const bool recorded) {
    if (!places_before.has_value()) {
      return;
    }
    graph_layout before = std::move(*places_before);
    places_before.reset();
    if (before == places) {
      return;
    }
    if (recorded && !open_step.has_value()) {
      undone.push_back({ .name = std::string{ step_name }, .before = working, .places = std::move(before) });
      if (undone.size() > kMostSteps) {
        undone.erase(undone.begin());
      }
      redone.clear();
    }
    changed();
  }

  opt<animation_graph_editor_service::live_graph> animation_graph_editor_service::live(scene* played, const std::span<const natural_t> objects, const std::function<opt<filepath>(natural_t)>& file_of) const {
    if (!opened || played == nullptr || !(played->is_playing() || played->is_paused())) {
      return std::nullopt;
    }
    for (const natural_t object : objects) {
      animation_component* animation = played->has_object(object) ? played->try_get_component<animation_component>(object) : nullptr;
      /// one whose player has not begun is at no state yet: its first tick begins it
      if (animation == nullptr || animation->graph_asset_id == 0 || !animation->player.runs(animation->graph)) {
        continue;
      }
      const opt<filepath> file = file_of(animation->graph_asset_id);
      if (file.has_value() && same_file(*file, path)) {
        return live_graph{ .object = object, .player = &animation->player };
      }
    }
    return std::nullopt;
  }

  bool animation_graph_editor_service::is_file(const filepath& other) const {
    return opened && same_file(other, path);
  }

  filepath animation_graph_editor_service::preview_file() const {
    filepath file = places_file();
    return file.empty() ? file : file.replace_extension(".preview.toml");
  }

  void animation_graph_editor_service::read_preview() {
    shown_model.clear();
    const filepath file = preview_file();
    const opt<std::string> text = file.empty() ? std::nullopt : text_of(file);
    if (!text.has_value()) {
      return;
    }
    /// one line: model = "<the path>"
    const size_t key = text->find("model");
    const size_t first = key != std::string::npos ? text->find('"', key) : std::string::npos;
    const size_t last = first != std::string::npos ? text->find('"', first + 1) : std::string::npos;
    if (last != std::string::npos) {
      shown_model = text->substr(first + 1, last - first - 1);
    }
  }

  void animation_graph_editor_service::set_preview_model(const std::string_view model) {
    if (!opened || shown_model == model) {
      return;
    }
    shown_model = model;
    ++changes;
    const filepath file = preview_file();
    if (file.empty()) {
      return;
    }
    std::error_code ec;
    if (shown_model.empty()) {
      std::filesystem::remove(file, ec);
      return;
    }
    std::filesystem::create_directories(file.parent_path(), ec);
    if (!write_text(file, std::format("model = \"{}\"\n", shown_model))) {
      CORE_LOG_WARN("[EDITOR] The animation graph's preview model cannot be written to '{}'. It is kept until the graph is closed.", file.generic_string());
    }
  }

  void animation_graph_editor_service::follow_copy() {
    if (played_made && same_animation_graph(played_from, working)) {
      return;
    }
    played_made = true;
    played_from = working;
    animation_graph next = working;
    playable = next.link().empty();
    if (!playable) {
      return;
    }
    /// as the renderer gives a graph other contents where it is: a player on the contents
    ///  before is begun again, and keeps the values of the names that stayed
    next.replaced = played.serial;
    next.replaced_parameters.clear();
    for (const graph_parameter& parameter : played.parameters) {
      next.replaced_parameters.push_back(parameter.name);
    }
    next.serial = ++played_serial;
    played = std::move(next);
  }

  bool animation_graph_editor_service::preview_advance(const float delta_time, const skeleton& skel, const graph_player::clip_finder& find, pose& out) {
    if (!opened) {
      return false;
    }
    follow_copy();
    if (!playable) {
      return false;
    }
    /// what it enters and leaves is told to nobody: it is no object of a game
    ostd::vector<graph_notice> told;
    if (!preview.runs(&played) && !preview.begin(played, told)) {
      return false;
    }
    preview.advance(previewing ? delta_time : 0.f, skel, find, out, told);
    return true;
  }

  graph_player* animation_graph_editor_service::preview_player() {
    return opened && playable && preview.runs(&played) ? &preview : nullptr;
  }

}  // namespace other
