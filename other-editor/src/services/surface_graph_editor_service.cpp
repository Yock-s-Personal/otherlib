/**
 * \file services/surface_graph_editor_service.cpp
 **/
#include "services/surface_graph_editor_service.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>

#include "core/profiler.hpp"

namespace other {
  namespace {

    constexpr size_t kMostSteps = 256;
    constexpr std::string_view kNotOpen = "No surface graph is open.";
    constexpr std::string_view kNoSuch = "The graph has no such thing: it changed since it was drawn.";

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

    /// why a `.surface` file cannot be written where one is: no graph wrote the one there
    std::string in_the_way(const filepath& surface) {
      const opt<std::string> there = text_of(surface);
      if (there.has_value() && !written_from_a_surface_graph(*there)) {
        return std::format("'{}' is there and no graph wrote it: it is not written over. Move it, or call the graph something else.", surface.filename().string());
      }
      return {};
    }

  }  // namespace

  int64_t surface_graph_editor_service::file_written_at(const filepath& file) {
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(file, ec);
    return ec ? 0 : static_cast<int64_t>(written.time_since_epoch().count());
  }

  void surface_graph_editor_service::forget_steps() {
    undone.clear();
    redone.clear();
    open_step.reset();
  }

  filepath surface_graph_editor_service::surface_file() const {
    filepath surface = path;
    return surface.replace_extension(".surface");
  }

  std::string surface_graph_editor_service::open(const filepath& file) {
    PROFILE_SECTION("surface_graph_editor_service::open");
    surface_graph_parse_result read = read_surface_graph_file(file);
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
    ++changes;
    return {};
  }

  void surface_graph_editor_service::close() {
    if (!opened) {
      return;
    }
    opened = false;
    path.clear();
    saved = {};
    working = {};
    disk_changed = false;
    forget_steps();
    ++changes;
  }

  ostd::vector<surface_graph_problem> surface_graph_editor_service::problems() const {
    return opened ? surface_graph_problems(working) : ostd::vector<surface_graph_problem>{};
  }

  std::string surface_graph_editor_service::text() const {
    return opened ? surface_graph_text(working, path.filename().string()) : std::string{};
  }

  std::string surface_graph_editor_service::change(const std::string_view step_name, const std::function<std::string()>& make) {
    if (!opened) {
      return std::string{ kNotOpen };
    }
    const bool own_step = !open_step.has_value();
    if (own_step) {
      begin_step(step_name);
    }
    std::string refusal = make();
    if (own_step) {
      end_step();
    } else if (refusal.empty()) {
      ++changes;
    }
    return refusal;
  }

  std::string surface_graph_editor_service::add_node(const std::string_view kind, const glm::vec2& at, natural_t* out_id) {
    return change("Add a Node", [&]() -> std::string {
      const opt<size_t> found = find_surface_node_kind(kind);
      if (!found.has_value()) {
        return std::format("'{}' is no kind of node.", kind);
      }
      if (surface_node_kinds()[*found].is(kNodeFixed)) {
        return std::format("A graph has one '{}', and has it already.", surface_node_kinds()[*found].title);
      }
      const natural_t id = working.free_id();
      working.nodes.push_back(new_surface_graph_node(*found, id, at));
      if (out_id != nullptr) {
        *out_id = id;
      }
      return {};
    });
  }

  std::string surface_graph_editor_service::remove_node(const natural_t id) {
    return change("Remove a Node", [&]() -> std::string {
      const surface_graph_node* node = working.find(id);
      if (node == nullptr) {
        return std::string{ kNoSuch };
      }
      if (surface_node_kinds()[node->kind].is(kNodeFixed)) {
        return std::format("'{}' is one of the graph's two ends: it stays.", surface_node_kinds()[node->kind].title);
      }
      std::erase_if(working.nodes, [id](const surface_graph_node& one) -> bool { return one.id == id; });
      for (surface_graph_node& other_node : working.nodes) {
        for (surface_graph_input& input : other_node.inputs) {
          if (input.from == id) {
            input.from = 0;
            input.output = 0;
          }
        }
      }
      return {};
    });
  }

  std::string surface_graph_editor_service::link(const natural_t from, const uint8_t output, const natural_t to, const uint8_t input) {
    return change("Join Two Nodes", [&]() -> std::string {
      if (std::string refusal = surface_graph_link_refusal(working, from, output, to, input); !refusal.empty()) {
        return refusal;
      }
      surface_graph_input& joined = working.find(to)->inputs[input];
      joined.from = from;
      joined.output = output;
      return {};
    });
  }

  std::string surface_graph_editor_service::unlink(const natural_t to, const uint8_t input) {
    return change("Take a Link Off", [&]() -> std::string {
      surface_graph_node* node = working.find(to);
      if (node == nullptr || input >= node->inputs.size()) {
        return std::string{ kNoSuch };
      }
      node->inputs[input].from = 0;
      node->inputs[input].output = 0;
      return {};
    });
  }

  std::string surface_graph_editor_service::set_name(const natural_t id, const std::string_view name) {
    return change("Name a Node", [&]() -> std::string {
      surface_graph_node* node = working.find(id);
      if (node == nullptr || !surface_node_kinds()[node->kind].is(kNodeNamed)) {
        return std::string{ kNoSuch };
      }
      if (const opt<std::string> why = name.empty() ? std::nullopt : surface_graph_name_problem(name); why.has_value()) {
        return *why;
      }
      const bool taken = !name.empty() && std::ranges::any_of(working.nodes, [&](const surface_graph_node& one) -> bool { return one.id != id && one.name == name; });
      if (taken) {
        return std::format("Another node is called '{}'.", name);
      }
      node->name = std::string{ name };
      return {};
    });
  }

  std::string surface_graph_editor_service::set_value(const natural_t id, const glm::vec4& value) {
    return change("Change a Value", [&]() -> std::string {
      surface_graph_node* node = working.find(id);
      if (node == nullptr || !surface_node_kinds()[node->kind].is(kNodeValued)) {
        return std::string{ kNoSuch };
      }
      node->value = value;
      return {};
    });
  }

  std::string surface_graph_editor_service::set_input_value(const natural_t id, const uint8_t input, const glm::vec4& value) {
    return change("Change a Value", [&]() -> std::string {
      surface_graph_node* node = working.find(id);
      if (node == nullptr || input >= node->inputs.size()) {
        return std::string{ kNoSuch };
      }
      node->inputs[input].value = value;
      return {};
    });
  }

  std::string surface_graph_editor_service::set_code(const natural_t id, const std::string_view code) {
    return change("Change a Node's Code", [&]() -> std::string {
      surface_graph_node* node = working.find(id);
      if (node == nullptr || !surface_node_kinds()[node->kind].is(kNodeCode)) {
        return std::string{ kNoSuch };
      }
      if (code.find_first_of("\r\n") != std::string_view::npos) {
        return "A node's code is one line.";
      }
      node->code = std::string{ code };
      return {};
    });
  }

  std::string surface_graph_editor_service::set_size(const natural_t id, const uint8_t size) {
    return change("Change a Node's Size", [&]() -> std::string {
      surface_graph_node* node = working.find(id);
      if (node == nullptr || !surface_node_kinds()[node->kind].is(kNodeSized)) {
        return std::string{ kNoSuch };
      }
      const surface_node_kind& kind = surface_node_kinds()[node->kind];
      if (size < kind.least_size || size > kind.most_size) {
        return std::format("A '{}' is {} to {} numbers.", kind.title, kind.least_size, kind.most_size);
      }
      node->size = size;
      return {};
    });
  }

  std::string surface_graph_editor_service::move_node(const natural_t id, const glm::vec2& at) {
    return change("Move a Node", [&]() -> std::string {
      surface_graph_node* node = working.find(id);
      if (node == nullptr) {
        return std::string{ kNoSuch };
      }
      node->at = at;
      return {};
    });
  }

  void surface_graph_editor_service::begin_step(const std::string_view name) {
    if (!opened || open_step.has_value()) {
      return;
    }
    open_step = step{ .name = std::string{ name }, .before = working };
  }

  void surface_graph_editor_service::end_step() {
    if (!open_step.has_value()) {
      return;
    }
    /// a step in which nothing changed is no step
    if (!(open_step->before == working)) {
      undone.push_back(std::move(*open_step));
      if (undone.size() > kMostSteps) {
        undone.erase(undone.begin());
      }
      redone.clear();
      ++changes;
    }
    open_step.reset();
  }

  void surface_graph_editor_service::undo() {
    if (undone.empty() || open_step.has_value()) {
      return;
    }
    step back = std::move(undone.back());
    undone.pop_back();
    redone.push_back({ .name = back.name, .before = std::move(working) });
    working = std::move(back.before);
    ++changes;
  }

  void surface_graph_editor_service::redo() {
    if (redone.empty() || open_step.has_value()) {
      return;
    }
    step forward = std::move(redone.back());
    redone.pop_back();
    undone.push_back({ .name = forward.name, .before = std::move(working) });
    working = std::move(forward.before);
    ++changes;
  }

  std::string surface_graph_editor_service::save() {
    PROFILE_SECTION("surface_graph_editor_service::save");
    if (!opened) {
      return std::string{ kNotOpen };
    }
    end_step();
    if (const ostd::vector<surface_graph_problem> wrong = problems(); !wrong.empty()) {
      return std::format("It is not saved while something is wrong with it: {}", wrong.front().text);
    }
    const filepath surface = surface_file();
    if (std::string refusal = in_the_way(surface); !refusal.empty()) {
      return refusal;
    }
    if (std::string refusal = write_surface_graph_file(path, working); !refusal.empty()) {
      return refusal;
    }
    if (!write_text(surface, text())) {
      return std::format("The graph is written, and '{}' could not be: the shader is as it was.", surface.generic_string());
    }
    saved = working;
    saved_at = written_at(path);
    disk_changed = false;
    ++changes;
    return {};
  }

  bool surface_graph_editor_service::check_disk() {
    if (!opened) {
      return false;
    }
    const int64_t now = written_at(path);
    if (now == saved_at) {
      return disk_changed;
    }
    saved_at = now;

    surface_graph_parse_result on_disk = read_surface_graph_file(path);
    if (!on_disk.success()) {
      /// half written, wrong, or gone: looked at again the next time
      saved_at = 0;
      return disk_changed;
    }
    if (*on_disk.graph == saved) {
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

  std::string surface_graph_editor_service::reload() {
    if (!opened) {
      return std::string{ kNotOpen };
    }
    const filepath again = path;
    return open(again);
  }

  void surface_graph_editor_service::keep_copy() {
    if (disk_changed) {
      disk_changed = false;
      ++changes;
    }
  }

  std::string surface_graph_editor_service::create(const filepath& file) {
    PROFILE_SECTION("surface_graph_editor_service::create");
    std::error_code ec;
    filepath surface = file;
    surface.replace_extension(".surface");
    if (std::filesystem::exists(file, ec)) {
      return std::format("'{}' is there already.", file.filename().string());
    }
    if (std::filesystem::exists(surface, ec)) {
      return std::format("'{}' is there already, and a graph writes a file of that name.", surface.filename().string());
    }
    const surface_graph made = new_surface_graph(file.stem().string());
    if (std::string refusal = write_surface_graph_file(file, made); !refusal.empty()) {
      return refusal;
    }
    if (!write_text(surface, surface_graph_text(made, file.filename().string()))) {
      return std::format("The graph is written, and '{}' could not be.", surface.generic_string());
    }
    return {};
  }

}  // namespace other
