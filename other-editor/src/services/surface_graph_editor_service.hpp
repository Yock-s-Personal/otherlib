/**
 * \file services/surface_graph_editor_service.hpp
 * one surface graph as the editor changes it: a copy of what its file holds, which is
 * the editor's own until it is saved, with an undo of its own, and it knows when its
 * file was written by something else. a save writes the graph and, beside it, the
 * `.surface` file made from it, which is what the engine reads
 **/
#ifndef OTHER_EDITOR_SERVICES_SURFACE_GRAPH_EDITOR_SERVICE_HPP
#define OTHER_EDITOR_SERVICES_SURFACE_GRAPH_EDITOR_SERVICE_HPP

#include <functional>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "services/surface_graph.hpp"

namespace other {

  class surface_graph_editor_service {
   public:
    /// when a file was last written, as a number that only tells a change. replaced in a test
    std::function<int64_t(const filepath&)> written_at = file_written_at;

    /// each of these answers empty when it was done, and otherwise why it was not
    std::string open(const filepath& file);
    void close();
    bool is_open() const { return opened; }
    const filepath& file() const { return path; }
    /// the `.surface` file a save writes: the graph's own with that ending
    filepath surface_file() const;
    const surface_graph& copy() const { return working; }
    /// the copy is not what the file holds. where a node is drawn is part of it
    bool dirty() const { return opened && !(working == saved); }
    /// goes up whenever the copy or what is known of its file is not what it was
    uint64_t revision() const { return changes; }
    /// what is wrong with what the copy would write. one with any is not saved
    ostd::vector<surface_graph_problem> problems() const;
    /// the `.surface` text the copy would write as it stands
    std::string text() const;

    /// out_id: the node that was made
    std::string add_node(std::string_view kind, const glm::vec2& at, natural_t* out_id = nullptr);
    /// what was joined to it is not joined to anything. an end is not removed
    std::string remove_node(natural_t id);
    /// whatever was joined to the input before is not
    std::string link(natural_t from, uint8_t output, natural_t to, uint8_t input);
    std::string unlink(natural_t to, uint8_t input);
    /// empty: it is written into the text and is no uniform
    std::string set_name(natural_t id, std::string_view name);
    std::string set_value(natural_t id, const glm::vec4& value);
    std::string set_input_value(natural_t id, uint8_t input, const glm::vec4& value);
    std::string set_code(natural_t id, std::string_view code);
    std::string set_size(natural_t id, uint8_t size);
    std::string move_node(natural_t id, const glm::vec2& at);

    /// what is changed between the two is one step of the undo: a field dragged, or
    ///  several nodes moved or removed at once
    void begin_step(std::string_view name);
    void end_step();
    bool can_undo() const { return !undone.empty(); }
    bool can_redo() const { return !redone.empty(); }
    std::string_view undo_name() const { return undone.empty() ? std::string_view{} : std::string_view{ undone.back().name }; }
    void undo();
    void redo();

    /// writes the graph's file and the `.surface` file beside it. refused while anything
    ///  is wrong with the copy, and where a `.surface` file no graph wrote is in the way
    std::string save();

    /// as the material editor's: true when the file was written by something else while
    ///  the copy has changes of its own; with none it is read again at once
    bool check_disk();
    bool changed_on_disk() const { return disk_changed; }
    std::string reload();
    /// the copy stays: the file is written over by the next save
    void keep_copy();

    /// a new file: a graph named for it with its two ends, and its `.surface` file.
    ///  refused when either is there
    std::string create(const filepath& file);

    static int64_t file_written_at(const filepath& file);

   private:
    struct step {
      std::string name;
      surface_graph before;
    };

    /// runs one change as a step of its own, or as part of the step that is open
    std::string change(std::string_view step_name, const std::function<std::string()>& make);
    void forget_steps();

    bool opened = false;
    filepath path;
    surface_graph saved;
    surface_graph working;
    int64_t saved_at = 0;
    bool disk_changed = false;
    uint64_t changes = 0;

    ostd::vector<step> undone;
    ostd::vector<step> redone;
    opt<step> open_step = std::nullopt;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_SURFACE_GRAPH_EDITOR_SERVICE_HPP
