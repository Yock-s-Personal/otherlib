/**
 * \file services/scene_graph_service.cpp
 **/
#include "services/scene_graph_service.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>

#include "core/logger.hpp"
#include "core/profiler.hpp"

namespace other {
  namespace {

    constexpr std::string_view kLayoutFileName = "scene-graph.toml";
    /// what a step is counted as against the undo's limit: a description is small
    constexpr size_t kStepBytes = 4096;

    opt<std::string> text_of(const filepath& path) {
      std::ifstream file(path, std::ios::binary);
      if (!file.is_open()) {
        return std::nullopt;
      }
      return std::string{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }

    bool write_text(const filepath& path, const std::string_view text) {
      std::ofstream file(path, std::ios::binary | std::ios::trunc);
      if (!file.is_open()) {
        return false;
      }
      file.write(text.data(), static_cast<std::streamsize>(text.size()));
      return file.good();
    }

  }  // namespace

  void scene_graph_service::follow(const opt<filepath>& file, uint64_t stamp) {
    if (file == project_file) {
      if (stamp != followed_stamp) {
        followed_stamp = stamp;
        read_again();
      }
      return;
    }

    PROFILE_SECTION("scene_graph_service::follow");
    project_file = file;
    followed_stamp = stamp;
    history.clear();
    placing = false;
    stepping = false;
    current = {};
    read_problems.clear();
    ++changes;
    if (!project_file.has_value()) {
      return;
    }

    read_again();
    if (const opt<std::string> text = text_of(layout_file()); text.has_value()) {
      graph_layout_reading reading = read_graph_layout(*text);
      for (const std::string& problem : reading.problems) {
        CORE_LOG_WARN("[EDITOR] The scene graph's layout '{}': {}.", layout_file().generic_string(), problem);
      }
      current.layout = std::move(reading.layout);
    }
  }

  void scene_graph_service::read_again() {
    PROFILE_SECTION("scene_graph_service::read_again");
    if (!project_file.has_value()) {
      return;
    }
    const opt<std::string> text = text_of(*project_file);
    if (!text.has_value()) {
      return;
    }

    scene_graph_reading reading;
    try {
      reading = read_scene_graph(toml::parse(*text));
    } catch (const std::exception&) {
      /// a file caught half written, or one that is wrong: the project says so, and the
      ///  graph that was read stays
      return;
    }
    const bool differs = !(reading.graph == current.graph) || !std::ranges::equal(reading.problems, read_problems);
    current.graph = std::move(reading.graph);
    read_problems = std::move(reading.problems);
    if (differs) {
      ++changes;
    }
  }

  filepath scene_graph_service::layout_file() const {
    return project_file.has_value() ? editor_data_folder(*project_file) / kLayoutFileName : filepath{};
  }

  std::string scene_graph_service::put(const document& from, const document& to) {
    PROFILE_SECTION("scene_graph_service::put");
    if (!project_file.has_value()) {
      return "No project is open.";
    }

    if (!(from.graph == to.graph)) {
      /// the file as it is now: what was changed in it by hand outside the graph is kept
      const opt<std::string> text = text_of(*project_file);
      if (!text.has_value()) {
        return std::format("The project file '{}' cannot be opened.", project_file->generic_string());
      }
      const opt<std::string> written = write_scene_graph(*text, to.graph);
      if (!written.has_value()) {
        return "The project file cannot be written with that change: it would not read back as what was asked for.";
      }
      if (!write_text(*project_file, *written)) {
        return std::format("The project file '{}' cannot be written.", project_file->generic_string());
      }
    }

    if (!(from.layout == to.layout)) {
      std::error_code ec;
      std::filesystem::create_directories(editor_data_folder(*project_file), ec);
      if (!write_text(layout_file(), graph_layout_text(to.layout))) {
        /// the graph is the project's and was written; where its nodes are is only the editor's
        CORE_LOG_WARN("[EDITOR] The scene graph's layout '{}' cannot be written. It is kept until the editor closes.", layout_file().generic_string());
      }
    }
    return {};
  }

  void scene_graph_service::become(const document& from, const document& to) {
    if (const std::string refusal = put(from, to); !refusal.empty()) {
      CORE_LOG_ERROR("[EDITOR] The scene graph was not changed: {}", refusal);
      return;
    }
    const bool graph_differs = !(from.graph == to.graph);
    current = to;
    ++changes;
    if (graph_differs && file_was_written) {
      file_was_written();
    }
  }

  void scene_graph_service::begin_step(const std::string_view step) {
    if (stepping) {
      return;
    }
    stepping = true;
    step_name = step;
    step_document = current;
  }

  std::string scene_graph_service::end_step() {
    if (!stepping) {
      return {};
    }
    stepping = false;
    return commit(step_name, std::move(step_document));
  }

  std::string scene_graph_service::commit(const std::string_view step, document after) {
    PROFILE_SECTION("scene_graph_service::commit");
    if (stepping) {
      step_document = std::move(after);
      return {};
    }
    const bool graph_differs = !(current.graph == after.graph);
    if (!graph_differs && current.layout == after.layout) {
      return {};
    }
    if (std::string refusal = put(current, after); !refusal.empty()) {
      return refusal;
    }

    const document before = std::move(current);
    current = std::move(after);
    ++changes;
    history.record({
      .apply = [this, before, after = current]() { become(before, after); },
      .undo = [this, before, after = current]() { become(after, before); },
      .name = std::string{ step },
      .bytes = kStepBytes,
    });
    if (graph_differs && file_was_written) {
      file_was_written();
    }
    return {};
  }

  std::string scene_graph_service::apply(const std::string_view step, const scene_graph_edit& edited) {
    if (!edited) {
      return edited.refusal;
    }
    if (!project_file.has_value()) {
      return "No project is open.";
    }
    return commit(step, { .graph = *edited.graph, .layout = layout() });
  }

  std::string scene_graph_service::rename_scene(const std::string_view name, const std::string_view new_name) {
    const scene_graph_edit edited = other::rename_scene(graph(), name, new_name);
    if (!edited) {
      return edited.refusal;
    }
    if (!project_file.has_value()) {
      return "No project is open.";
    }
    document after = { .graph = *edited.graph, .layout = layout() };
    after.layout.rename(name, new_name);
    return commit("Rename Scene", std::move(after));
  }

  void scene_graph_service::begin_places() {
    placing = true;
    pending_layout = layout();
  }

  void scene_graph_service::place(const std::string_view name, const glm::vec2& position) {
    if (placing) {
      pending_layout.place(name, position);
    }
  }

  void scene_graph_service::end_places(const std::string_view step, bool recorded) {
    if (!placing) {
      return;
    }
    placing = false;
    if (!recorded || !project_file.has_value()) {
      /// said back by the window that drew them: nothing to tell it
      current.layout = std::move(pending_layout);
      return;
    }
    if (const std::string refusal = commit(step, { .graph = graph(), .layout = std::move(pending_layout) }); !refusal.empty()) {
      CORE_LOG_ERROR("[EDITOR] The scene graph's layout was not kept: {}", refusal);
    }
  }

  void scene_graph_service::undo() {
    history.undo();
  }

  void scene_graph_service::redo() {
    history.redo();
  }

}  // namespace other
