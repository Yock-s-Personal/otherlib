/**
 * \file model/animation_graph.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_ANIMATION_GRAPH_HPP
#define OTHER_RENDERER_MODEL_ANIMATION_GRAPH_HPP

#include <functional>
#include <string>
#include <string_view>

#include "core/defines.hpp"

#include "model/pose.hpp"

namespace other {

  /// a named value a script sets and a graph's transitions and blends read
  struct graph_parameter {
    enum value_kind : uint8_t {
      NUMBER = 0,
      WHOLE,
      FLAG,
      /// a flag the transition that used it puts down again
      TRIGGER,
    };

    std::string name;
    value_kind kind = NUMBER;
    /// what it is when a play begins. a flag or a trigger is up when it is not 0
    float starts_at = 0.f;
  };

  /// a clip as a state names one
  struct graph_clip {
    /// the path hash of an .oanim asset. with 0, name is a clip inside the object's own model
    natural_t asset = 0;
    std::string name;
    /// an .oanim as the graph's file names it, by where it is from that file. what loads
    ///  the graph makes asset of it
    std::string path;
  };

  struct graph_blend_clip {
    graph_clip clip;
    /// the value of the state's parameter at which the pose is this clip's alone
    float at = 0.f;
  };

  struct graph_state {
    std::string name;
    float speed = 1.f;
    bool looping = true;
    /// its motion is this clip, or with blend_by named the two of blend nearest that
    ///  parameter's value, mixed. a blend's clips run in step, each at the same part of its length
    graph_clip clip;
    std::string blend_by;
    ostd::vector<graph_blend_clip> blend;

    /// found by animation_graph::link
    int32_t blend_parameter = -1;
  };

  struct graph_condition {
    enum compare : uint8_t {
      GREATER = 0,
      LESS,
      EQUAL,
      NOT_EQUAL,
      /// the parameter is a trigger and is up
      TRIGGERED,
    };

    std::string parameter;
    compare how = GREATER;
    float value = 0.f;

    /// found by animation_graph::link
    int32_t parameter_index = -1;
  };

  struct graph_transition {
    /// empty: from any state
    std::string from;
    std::string to;
    /// taken when all of them hold
    ostd::vector<graph_condition> conditions;
    /// the part of its length the state has to have played since it began, before this is tried
    float exit_time = 0.f;
    /// seconds the pose of the state left is faded into the pose of the state entered
    float length = 0.f;

    /// found by animation_graph::link; from_index is -1 for any state
    int32_t from_index = -1;
    int32_t to_index = -1;
  };

  /// states, the transitions between them and the parameters those read. shared by every
  ///  object that runs it and unchanging once linked: an object's place in it is a graph_player
  struct animation_graph {
    std::string name;
    ostd::vector<graph_parameter> parameters;
    ostd::vector<graph_state> states;
    /// tried in this order, a state's own before those from any state
    ostd::vector<graph_transition> transitions;
    /// the state an object begins in
    std::string entry;

    /// found by link
    int32_t entry_index = -1;
    bool linked = false;

    /// given by what holds the graph each time it takes other contents where it is: a
    ///  player begun on the contents before is on none of these
    uint64_t serial = 0;
    /// the serial of the contents these took the place of, and their parameters' names:
    ///  a player begun on those keeps its values by name
    uint64_t replaced = 0;
    ostd::vector<std::string> replaced_parameters;

    int32_t find_state(std::string_view state_name) const;
    int32_t find_parameter(std::string_view parameter_name) const;

    /// finds every state and parameter the graph names and sorts each blend by its values.
    ///  what is wrong with it comes back, a line each: a graph with any is not played
    ostd::vector<std::string> link();
  };

  /// the same parameters, states, transitions and entry: what a file holds of a graph
  bool same_animation_graph(const animation_graph& a, const animation_graph& b);

  /// files are data: a graph that cannot be read, or names what it has not, is an error
  ///  result that says what is wrong, never an assert
  struct animation_graph_parse_result {
    opt<animation_graph> graph;
    std::string error;
    ostd::vector<std::string> warnings;

    bool success() const { return graph.has_value(); }
  };

  /// a graph from its file, which is a file of declarations, read by what
  ///  set_animation_graph_reader was given, and linked. safe on any thread
  animation_graph_parse_result read_animation_graph_file(const filepath& path);

  /// a file of declarations is a file of the command language, which is above the
  ///  renderer. whatever starts the engine says how one is read
  using animation_graph_reader = animation_graph_parse_result (*)(const filepath& path);
  void set_animation_graph_reader(animation_graph_reader reader);

  /// what a player did in a tick that is told outside it
  struct graph_notice {
    enum kind : uint8_t {
      LEFT = 0,
      ENTERED,
      /// a state that does not loop came to its end
      FINISHED,
    };

    kind what = ENTERED;
    int32_t state = -1;
  };

  /// one object's place in a graph: its parameters' values, the state it is in and how
  ///  far into it, and the transition under way
  class graph_player {
   public:
    /// the clip a state names, or nullptr while there is none to play
    using clip_finder = std::function<const animation_clip*(const graph_clip&)>;

    /// at the entry state, with the parameters at what the graph says. false, and nothing
    ///  is played, for a graph that is not linked. begun again where its graph was given
    ///  other contents, it keeps the values of the parameters that kept their names
    bool begin(const animation_graph& graph, ostd::vector<graph_notice>& told);
    void end();
    /// false too once the graph was given other contents: it is begun again then
    bool runs(const animation_graph* graph) const { return graph != nullptr && of == graph && began == graph->serial; }

    /// the frame's time passes, a transition is taken or gone on with, and the pose is
    ///  written. a transition under way is not broken by another
    void advance(float delta_time, const skeleton& skel, const clip_finder& find, pose& out, ostd::vector<graph_notice>& told);

    /// a whole number is rounded; a flag or a trigger is up for anything but 0. false for a
    ///  name the graph has not
    bool set(std::string_view parameter, float value);
    opt<float> value(std::string_view parameter) const;
    /// to that state over some seconds at the next advance, whatever the transitions say
    bool go_to(std::string_view state, float seconds);

    const animation_graph* graph() const { return of; }
    /// the state it is in: the one a transition leaves, until the transition is over
    int32_t state() const { return now.state; }
    /// the state a transition under way enters, or -1
    int32_t entering() const { return next.state; }
    bool in_transition() const { return next.state >= 0; }
    /// the part of its length the state is at, 0 to 1
    float phase() const { return now.phase; }
    /// how far the transition under way is, 0 to 1
    float faded() const { return next.state >= 0 && fade_length > 0.f ? fade / fade_length : 0.f; }

   private:
    /// a state being played
    struct slot {
      int32_t state = -1;
      /// the part of its length it is at, 0 to 1
      float phase = 0.f;
      /// the parts of its length played since it began, never wrapped
      float played = 0.f;
      bool ended = false;
    };

    /// a clip found for the skeleton it was bound to: found again each tick, since a
    ///  reload puts another clip under the same name
    struct bound_clip {
      const animation_clip* clip = nullptr;
      const skeleton* skel = nullptr;
      clip_binding binding;
      bool fits = false;
    };

    /// what a state's pose is made of as the parameters stand
    struct motion {
      bound_clip* a = nullptr;
      bound_clip* b = nullptr;
      float alpha = 0.f;
      float length = 0.f;
    };

    slot begun(int32_t state) const;
    bound_clip& bind(int32_t state, size_t index, const graph_clip& clip, const skeleton& skel, const clip_finder& find);
    motion motion_of(int32_t state, const skeleton& skel, const clip_finder& find);
    void pass_time(slot& playing, float delta_time, float length, ostd::vector<graph_notice>& told) const;
    bool holds(const graph_transition& transition) const;
    void start(int32_t state, float seconds, ostd::vector<graph_notice>& told);
    void arrive(ostd::vector<graph_notice>& told);
    void sample(const slot& playing, const skeleton& skel, const clip_finder& find, pose& out);

    /// on the graph as it stands. what holds a graph keeps it where it is, so of is read
    bool on_it() const { return of != nullptr && began == of->serial; }

    const animation_graph* of = nullptr;
    /// the graph's serial when this began on it
    uint64_t began = 0;
    /// index-aligned with the graph's parameters
    ostd::vector<float> values;
    slot now;
    slot next;
    float fade = 0.f;
    float fade_length = 0.f;
    /// what a script asked for since the last advance
    int32_t asked_state = -1;
    float asked_seconds = 0.f;

    /// by state, then by the state's clips
    ostd::vector<ostd::vector<bound_clip>> bound;
    /// by state: that it has nothing that fits the model was said
    ostd::vector<uint8_t> said;
    pose fade_pose;
    pose blend_pose;
  };

}  // namespace other

#endif  // OTHER_RENDERER_MODEL_ANIMATION_GRAPH_HPP
