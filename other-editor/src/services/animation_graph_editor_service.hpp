/**
 * \file services/animation_graph_editor_service.hpp
 * one animation graph as the editor changes it: a copy of what its file holds, which is
 * the editor's own until it is saved, with an undo of its own, and it knows when its file
 * was written by something else. where its nodes are drawn is the editor's working data:
 * a file a graph in the project's `.other` folder, written as the nodes are moved
 **/
#ifndef OTHER_EDITOR_SERVICES_ANIMATION_GRAPH_EDITOR_SERVICE_HPP
#define OTHER_EDITOR_SERVICES_ANIMATION_GRAPH_EDITOR_SERVICE_HPP

#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "model/animation_graph.hpp"

#include "services/graph_layout.hpp"

namespace other {

  class scene;

  class animation_graph_editor_service {
   public:
    /// what the node every state can be left from is called where places are kept and a
    ///  transition is asked for. no state can be called it: it is not a word
    static constexpr std::string_view kAnyState = "<any>";

    /// set by whoever starts it. each may be left unset, which a test does
    /// the folder the editor keeps its working data for the project in. unset, where the
    ///  nodes are is kept until the graph is closed
    std::function<filepath()> data_folder = nullptr;
    /// when a file was last written, as a number that only tells a change. replaced in a test
    std::function<int64_t(const filepath&)> written_at = file_written_at;

    /// each of these answers empty when it was done, and otherwise why it was not
    std::string open(const filepath& file);
    void close();
    bool is_open() const { return opened; }
    const filepath& file() const { return path; }
    const animation_graph& copy() const { return working; }
    /// the copy is not what the file holds. where the nodes are is no part of it
    bool dirty() const { return opened && !same_animation_graph(working, saved); }
    /// goes up whenever the copy, its places, or what is known of its file is not what it was
    uint64_t revision() const { return changes; }
    /// what is wrong with the copy as it stands, a line each. one with any is not saved:
    ///  the engine would not read it back
    ostd::vector<std::string> problems() const;

    std::string add_parameter(std::string_view name, graph_parameter::value_kind kind);
    /// refused while a condition or a blend reads it
    std::string remove_parameter(size_t index);
    /// it has its new name in every condition and blend that reads it
    std::string rename_parameter(size_t index, std::string_view name);
    /// a condition on one that became a trigger asks for it, and on one that no longer is, compares
    std::string set_parameter(size_t index, graph_parameter::value_kind kind, float starts_at);

    /// the first state is the entry. at is where its node goes, when that was asked for
    std::string add_state(std::string_view name, opt<glm::vec2> at = std::nullopt);
    /// its transitions go with it, and the entry is the first state left. the last is kept
    std::string remove_state(size_t index);
    std::string rename_state(size_t index, std::string_view name);
    std::string set_state(size_t index, float speed, bool looping);
    /// a clip inside the object's own model by its name, or an .oanim by its path from
    ///  where the graph's file is. blend_clip -1 is the state's own clip
    std::string set_clip(size_t state, int32_t blend_clip, std::string_view name, std::string_view clip_path);
    /// the number its clips are mixed along. empty: it plays its own clip
    std::string set_blend_by(size_t state, std::string_view parameter);
    std::string add_blend_clip(size_t state);
    std::string remove_blend_clip(size_t state, size_t index);
    std::string set_blend_at(size_t state, size_t index, float at);
    std::string set_entry(size_t state);

    /// from empty or kAnyState: from any state. it goes after the others
    std::string add_transition(std::string_view from, std::string_view to);
    std::string remove_transition(size_t index);
    /// every transition from one to the other: what a link of the canvas is
    std::string remove_link(std::string_view from, std::string_view to);
    /// earlier or later among all of them, which is the order they are tried in
    std::string move_transition(size_t index, int32_t by);
    std::string set_transition(size_t index, float exit_time, float length);
    /// on the first parameter. refused in a graph with none
    std::string add_condition(size_t transition);
    std::string remove_condition(size_t transition, size_t index);
    /// a trigger is only asked for, and nothing else is: how is made to suit the parameter
    std::string set_condition(size_t transition, size_t index, std::string_view parameter, graph_condition::compare how, float value);

    /// what is changed between the two is one step of the undo: a field dragged, or
    ///  several things removed at once
    void begin_step(std::string_view name);
    void end_step();
    bool can_undo() const { return !undone.empty(); }
    bool can_redo() const { return !redone.empty(); }
    std::string_view undo_name() const { return undone.empty() ? std::string_view{} : std::string_view{ undone.back().name }; }
    void undo();
    void redo();

    /// writes the file. refused while anything is wrong with the copy
    std::string save();

    /// as the material editor's: true when the file was written by something else while
    ///  the copy has changes of its own; with none it is read again at once
    bool check_disk();
    bool changed_on_disk() const { return disk_changed; }
    std::string reload();
    /// the copy stays: the file is written over by the next save
    void keep_copy();

    /// a new file: a graph named for it with one state, its entry. refused when one is there
    std::string create(const filepath& file);

    /// where a node is, by its state's name or kAnyState. null when it has no place
    const glm::vec2* place_of(std::string_view node) const { return places.place_of(node); }
    /// the places set between the two are one change, and one step when recorded
    void begin_places();
    void set_place(std::string_view node, const glm::vec2& position);
    void end_places(std::string_view step_name, bool recorded);
    filepath places_file() const;

    /// an object that runs the graph in a game, and with it where it is in the graph
    struct live_graph {
      natural_t object = 0;
      graph_player* player = nullptr;
    };
    /// the first of the objects whose graph is the file that is open, in a scene that
    ///  plays or is held. file_of says which file an asset is
    opt<live_graph> live(scene* played, std::span<const natural_t> objects, const std::function<opt<filepath>(natural_t)>& file_of) const;
    /// whether a file is the one that is open, under whatever spelling
    bool is_file(const filepath& other) const;

    /// the model the window's preview shows the graph on, as the path a scene saves an
    ///  asset by. it is kept beside the graph's places and is no part of the graph. empty
    ///  when none was picked
    const std::string& preview_model() const { return shown_model; }
    void set_preview_model(std::string_view model);
    filepath preview_file() const;

    /// the copy played on its own, saved or not: held until it is played
    bool preview_playing() const { return previewing; }
    void preview_play() { previewing = opened; }
    void preview_pause() { previewing = false; }
    /// at the entry state again, with the parameters at what the graph says
    void preview_restart() { preview.end(); }
    /// moves the preview on by the time when it plays, and by none when it is held, and
    ///  gives its pose. a copy that changed is begun again, with the values of the
    ///  parameters that kept their names. false while the copy has anything wrong
    bool preview_advance(float delta_time, const skeleton& skel, const graph_player::clip_finder& find, pose& out);
    /// the preview's player once it has begun, or null
    graph_player* preview_player();

    static int64_t file_written_at(const filepath& file);

   private:
    struct step {
      std::string name;
      animation_graph before;
      graph_layout places;
    };

    void changed();
    void forget_steps();
    /// runs one change as a step of its own, or as part of the step that is open
    std::string change(std::string_view step_name, const std::function<std::string()>& make);
    void read_places();
    void write_places();
    void read_preview();
    /// makes played the copy as it stands, when it is not
    void follow_copy();

    bool opened = false;
    filepath path;
    animation_graph saved;
    animation_graph working;
    int64_t saved_at = 0;
    bool disk_changed = false;
    uint64_t changes = 0;

    graph_layout places;
    graph_layout written_places;
    opt<graph_layout> places_before = std::nullopt;

    std::string shown_model;
    /// the copy the preview's player is on, linked, and the copy that was made from
    animation_graph played;
    animation_graph played_from;
    bool played_made = false;
    bool playable = false;
    uint64_t played_serial = 0;
    graph_player preview;
    bool previewing = false;

    ostd::vector<step> undone;
    ostd::vector<step> redone;
    opt<step> open_step = std::nullopt;
  };

}  // namespace other

#endif  // OTHER_EDITOR_SERVICES_ANIMATION_GRAPH_EDITOR_SERVICE_HPP
