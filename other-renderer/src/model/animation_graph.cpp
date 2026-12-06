/**
 * \file model/animation_graph.cpp
 **/
#include "model/animation_graph.hpp"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/logger.hpp"
#include "core/profiler.hpp"

namespace other {
  namespace {

    constinit animation_graph_reader graph_reader = nullptr;

    bool same_clip(const graph_clip& a, const graph_clip& b) {
      return a.name == b.name && a.path == b.path;
    }

  }  // namespace

  void set_animation_graph_reader(const animation_graph_reader reader) {
    graph_reader = reader;
  }

  animation_graph_parse_result read_animation_graph_file(const filepath& path) {
    if (graph_reader == nullptr) {
      return { .error = std::format("'{}' is a file of declarations, and nothing that reads one has been started", path.string()) };
    }
    return graph_reader(path);
  }

  bool same_animation_graph(const animation_graph& a, const animation_graph& b) {
    const auto same_parameter = [](const graph_parameter& one, const graph_parameter& other) -> bool {
      return one.name == other.name && one.kind == other.kind && one.starts_at == other.starts_at;
    };
    const auto same_blend = [](const graph_blend_clip& one, const graph_blend_clip& other) -> bool {
      return one.at == other.at && same_clip(one.clip, other.clip);
    };
    const auto same_state = [&same_blend](const graph_state& one, const graph_state& other) -> bool {
      return one.name == other.name && one.speed == other.speed && one.looping == other.looping && same_clip(one.clip, other.clip) && one.blend_by == other.blend_by &&
        std::ranges::equal(one.blend, other.blend, same_blend);
    };
    const auto same_condition = [](const graph_condition& one, const graph_condition& other) -> bool {
      return one.parameter == other.parameter && one.how == other.how && one.value == other.value;
    };
    const auto same_transition = [&same_condition](const graph_transition& one, const graph_transition& other) -> bool {
      return one.from == other.from && one.to == other.to && one.exit_time == other.exit_time && one.length == other.length &&
        std::ranges::equal(one.conditions, other.conditions, same_condition);
    };
    return a.name == b.name && a.entry == b.entry && std::ranges::equal(a.parameters, b.parameters, same_parameter) && std::ranges::equal(a.states, b.states, same_state) &&
      std::ranges::equal(a.transitions, b.transitions, same_transition);
  }

  int32_t animation_graph::find_state(const std::string_view state_name) const {
    for (size_t i = 0; i < states.size(); ++i) {
      if (states[i].name == state_name) {
        return static_cast<int32_t>(i);
      }
    }
    return -1;
  }

  int32_t animation_graph::find_parameter(const std::string_view parameter_name) const {
    for (size_t i = 0; i < parameters.size(); ++i) {
      if (parameters[i].name == parameter_name) {
        return static_cast<int32_t>(i);
      }
    }
    return -1;
  }

  ostd::vector<std::string> animation_graph::link() {
    PROFILE_SECTION("animation_graph::link");
    ostd::vector<std::string> wrong;
    linked = false;

    for (size_t i = 0; i < parameters.size(); ++i) {
      if (parameters[i].name.empty()) {
        wrong.push_back("a parameter has no name");
      } else if (find_parameter(parameters[i].name) != static_cast<int32_t>(i)) {
        wrong.push_back(std::format("two parameters are named '{}'", parameters[i].name));
      }
    }

    if (states.empty()) {
      wrong.push_back("it has no states");
    }
    for (size_t i = 0; i < states.size(); ++i) {
      graph_state& state = states[i];
      if (state.name.empty()) {
        wrong.push_back("a state has no name");
      } else if (find_state(state.name) != static_cast<int32_t>(i)) {
        wrong.push_back(std::format("two states are named '{}'", state.name));
      }

      state.blend_parameter = -1;
      if (state.blend_by.empty()) {
        continue;
      }
      state.blend_parameter = find_parameter(state.blend_by);
      if (state.blend_parameter < 0) {
        wrong.push_back(std::format("the state '{}' blends by '{}', which is not a parameter", state.name, state.blend_by));
      } else if (const graph_parameter::value_kind kind = parameters[state.blend_parameter].kind; kind != graph_parameter::NUMBER && kind != graph_parameter::WHOLE) {
        wrong.push_back(std::format("the state '{}' blends by '{}', which is not a number", state.name, state.blend_by));
      }
      if (state.blend.empty()) {
        wrong.push_back(std::format("the state '{}' blends no clips", state.name));
      }
      std::ranges::stable_sort(state.blend, {}, &graph_blend_clip::at);
    }

    entry_index = find_state(entry);
    if (entry_index < 0 && !states.empty()) {
      wrong.push_back(std::format("its entry state '{}' is not one of its states", entry));
    }

    for (graph_transition& transition : transitions) {
      transition.from_index = transition.from.empty() ? -1 : find_state(transition.from);
      transition.to_index = find_state(transition.to);
      if (!transition.from.empty() && transition.from_index < 0) {
        wrong.push_back(std::format("a transition leaves '{}', which is not a state", transition.from));
      }
      if (transition.to_index < 0) {
        wrong.push_back(std::format("a transition enters '{}', which is not a state", transition.to));
      }
      for (graph_condition& condition : transition.conditions) {
        condition.parameter_index = find_parameter(condition.parameter);
        if (condition.parameter_index < 0) {
          wrong.push_back(std::format("a condition reads '{}', which is not a parameter", condition.parameter));
          continue;
        }
        const bool is_trigger = parameters[condition.parameter_index].kind == graph_parameter::TRIGGER;
        if (is_trigger != (condition.how == graph_condition::TRIGGERED)) {
          wrong.push_back(std::format("a condition on '{}' does not suit what it is: a trigger is asked for, and nothing else is", condition.parameter));
        }
      }
    }

    linked = wrong.empty();
    return wrong;
  }

  bool graph_player::begin(const animation_graph& graph, ostd::vector<graph_notice>& told) {
    /// on the contents these took the place of: its values are those parameters'
    const bool carries = of == &graph && graph.replaced != graph.serial && began == graph.replaced && values.size() == graph.replaced_parameters.size();
    const ostd::vector<float> carried = carries ? std::move(values) : ostd::vector<float>{};
    end();
    if (!graph.linked || graph.entry_index < 0) {
      return false;
    }

    of = &graph;
    began = graph.serial;
    values.resize(graph.parameters.size());
    for (size_t i = 0; i < graph.parameters.size(); ++i) {
      values[i] = graph.parameters[i].starts_at;
    }
    for (size_t i = 0; i < carried.size(); ++i) {
      set(graph.replaced_parameters[i], carried[i]);
    }
    bound.resize(graph.states.size());
    for (size_t i = 0; i < graph.states.size(); ++i) {
      bound[i].resize(graph.states[i].blend_by.empty() ? 1 : graph.states[i].blend.size());
    }
    said.assign(graph.states.size(), 0);

    now = begun(graph.entry_index);
    told.push_back({ .what = graph_notice::ENTERED, .state = now.state });
    return true;
  }

  void graph_player::end() {
    of = nullptr;
    began = 0;
    values.clear();
    bound.clear();
    said.clear();
    now = {};
    next = {};
    fade = 0.f;
    fade_length = 0.f;
    asked_state = -1;
    asked_seconds = 0.f;
  }

  bool graph_player::set(const std::string_view parameter, const float value) {
    const int32_t index = on_it() ? of->find_parameter(parameter) : -1;
    if (index < 0) {
      return false;
    }
    switch (of->parameters[index].kind) {
      case graph_parameter::NUMBER: values[index] = value; break;
      case graph_parameter::WHOLE: values[index] = std::round(value); break;
      case graph_parameter::FLAG:
      case graph_parameter::TRIGGER: values[index] = value != 0.f ? 1.f : 0.f; break;
      default: return false;
    }
    return true;
  }

  opt<float> graph_player::value(const std::string_view parameter) const {
    const int32_t index = on_it() ? of->find_parameter(parameter) : -1;
    if (index < 0) {
      return std::nullopt;
    }
    return values[index];
  }

  bool graph_player::go_to(const std::string_view state, const float seconds) {
    const int32_t index = on_it() ? of->find_state(state) : -1;
    if (index < 0) {
      return false;
    }
    asked_state = index;
    asked_seconds = std::max(seconds, 0.f);
    return true;
  }

  graph_player::slot graph_player::begun(const int32_t state) const {
    /// one played backwards begins at its end
    return { .state = state, .phase = of->states[state].speed < 0.f ? 1.f : 0.f };
  }

  graph_player::bound_clip& graph_player::bind(const int32_t state, const size_t index, const graph_clip& clip, const skeleton& skel, const clip_finder& find) {
    bound_clip& kept = bound[state][index];
    const animation_clip* found = find(clip);
    if (found == kept.clip && &skel == kept.skel && (found == nullptr || kept.binding.built_for(*found))) {
      return kept;
    }
    kept.clip = found;
    kept.skel = &skel;
    kept.fits = false;
    if (found != nullptr) {
      kept.binding.build(*found, skel);
      kept.fits = std::ranges::any_of(kept.binding.joint_of_track, [](const int16_t joint) -> bool {
        return joint >= 0;
      });
    }
    return kept;
  }

  graph_player::motion graph_player::motion_of(const int32_t state, const skeleton& skel, const clip_finder& find) {
    const graph_state& played = of->states[state];
    const auto length_of = [](const bound_clip* clip) -> float {
      return clip->clip != nullptr ? clip->clip->duration : 0.f;
    };

    motion made;
    if (played.blend_parameter < 0) {
      made.a = &bind(state, 0, played.clip, skel, find);
      made.b = made.a;
      made.length = length_of(made.a);
      return made;
    }

    /// the two clips either side of the parameter's value. past either end it is the end's alone
    const float at = values[played.blend_parameter];
    size_t above = 0;
    while (above < played.blend.size() && played.blend[above].at <= at) {
      ++above;
    }
    const size_t low = above == 0 ? 0 : above - 1;
    const size_t high = above == played.blend.size() ? low : above;
    made.a = &bind(state, low, played.blend[low].clip, skel, find);
    made.b = low == high ? made.a : &bind(state, high, played.blend[high].clip, skel, find);
    if (low != high) {
      const float span = played.blend[high].at - played.blend[low].at;
      made.alpha = span > 0.f ? std::clamp((at - played.blend[low].at) / span, 0.f, 1.f) : 0.f;
    }
    /// a clip that is not there yet has no say in how long the state is
    const float a_length = length_of(made.a);
    const float b_length = length_of(made.b);
    if (a_length <= 0.f || b_length <= 0.f) {
      made.length = std::max(a_length, b_length);
    } else {
      made.length = a_length + (b_length - a_length) * made.alpha;
    }
    return made;
  }

  void graph_player::pass_time(slot& playing, const float delta_time, const float length, ostd::vector<graph_notice>& told) const {
    const graph_state& state = of->states[playing.state];
    if (length <= 0.f || playing.ended) {
      return;
    }
    const float step = delta_time * state.speed / length;
    if (step == 0.f) {
      return;
    }
    playing.played += std::abs(step);
    playing.phase += step;
    if (state.looping) {
      playing.phase -= std::floor(playing.phase);
      return;
    }
    /// its end is where its speed takes it. it stops there and the pose stays
    const bool ended = (step > 0.f && playing.phase >= 1.f) || (step < 0.f && playing.phase <= 0.f);
    playing.phase = std::clamp(playing.phase, 0.f, 1.f);
    if (ended) {
      playing.ended = true;
      told.push_back({ .what = graph_notice::FINISHED, .state = playing.state });
    }
  }

  bool graph_player::holds(const graph_transition& transition) const {
    if (transition.exit_time > 0.f && now.played < transition.exit_time) {
      return false;
    }
    for (const graph_condition& condition : transition.conditions) {
      const float at = values[condition.parameter_index];
      bool held = false;
      switch (condition.how) {
        case graph_condition::GREATER: held = at > condition.value; break;
        case graph_condition::LESS: held = at < condition.value; break;
        case graph_condition::EQUAL: held = at == condition.value; break;
        case graph_condition::NOT_EQUAL: held = at != condition.value; break;
        case graph_condition::TRIGGERED: held = at != 0.f; break;
        default: break;
      }
      if (!held) {
        return false;
      }
    }
    return true;
  }

  void graph_player::start(const int32_t state, const float seconds, ostd::vector<graph_notice>& told) {
    next = begun(state);
    fade = 0.f;
    fade_length = seconds;
    if (fade_length <= 0.f) {
      arrive(told);
    }
  }

  void graph_player::arrive(ostd::vector<graph_notice>& told) {
    told.push_back({ .what = graph_notice::LEFT, .state = now.state });
    now = next;
    next = {};
    fade = 0.f;
    fade_length = 0.f;
    told.push_back({ .what = graph_notice::ENTERED, .state = now.state });
  }

  void graph_player::sample(const slot& playing, const skeleton& skel, const clip_finder& find, pose& out) {
    out.reset_to_bind(skel);
    const motion made = motion_of(playing.state, skel, find);
    const bool a_fits = made.a->clip != nullptr && made.a->fits;
    const bool b_fits = made.b != made.a && made.b->clip != nullptr && made.b->fits;

    if (a_fits) {
      sample_clip(*made.a->clip, made.a->binding, playing.phase * made.a->clip->duration, out);
    }
    if (b_fits && (made.alpha > 0.f || !a_fits)) {
      pose& other_pose = a_fits ? blend_pose : out;
      other_pose.reset_to_bind(skel);
      sample_clip(*made.b->clip, made.b->binding, playing.phase * made.b->clip->duration, other_pose);
      if (a_fits) {
        blend_poses(out, blend_pose, made.alpha, out);
      }
    }

    /// a clip still loading is waited for without a word. one that is there and moves
    ///  none of this model's joints, or is named and is not in the model, is said once
    const bool waited_for = made.a->clip == nullptr && of->states[playing.state].blend_parameter < 0 && of->states[playing.state].clip.asset != 0;
    if (!a_fits && !b_fits && !waited_for && said[playing.state] == 0) {
      said[playing.state] = 1;
      CORE_LOG_WARN("The state '{}' of the animation graph '{}' has no clip that fits the skeleton '{}': it stays in its bind pose.", of->states[playing.state].name, of->name, skel.name);
    }
  }

  void graph_player::advance(const float delta_time, const skeleton& skel, const clip_finder& find, pose& out, ostd::vector<graph_notice>& told) {
    PROFILE_SECTION("graph_player::advance");
    if (of == nullptr || now.state < 0) {
      out.reset_to_bind(skel);
      return;
    }

    pass_time(now, delta_time, motion_of(now.state, skel, find).length, told);

    if (asked_state >= 0) {
      /// a script's word goes before the graph's own: what was under way is over at once
      if (next.state >= 0) {
        arrive(told);
      }
      const int32_t asked = asked_state;
      asked_state = -1;
      start(asked, asked_seconds, told);
    } else if (next.state >= 0) {
      pass_time(next, delta_time, motion_of(next.state, skel, find).length, told);
      fade += delta_time;
      if (fade >= fade_length) {
        arrive(told);
      }
    } else {
      /// the state's own in the order they are listed, then those from any state. one
      ///  from any state to the state it is in already would be taken every frame
      const graph_transition* taken = nullptr;
      for (const graph_transition& transition : of->transitions) {
        if (transition.from_index == now.state && holds(transition)) {
          taken = &transition;
          break;
        }
      }
      if (taken == nullptr) {
        for (const graph_transition& transition : of->transitions) {
          if (transition.from_index < 0 && transition.to_index != now.state && holds(transition)) {
            taken = &transition;
            break;
          }
        }
      }
      if (taken != nullptr) {
        for (const graph_condition& condition : taken->conditions) {
          if (condition.how == graph_condition::TRIGGERED) {
            values[condition.parameter_index] = 0.f;
          }
        }
        start(taken->to_index, taken->length, told);
      }
    }

    sample(now, skel, find, out);
    if (next.state >= 0) {
      sample(next, skel, find, fade_pose);
      blend_poses(out, fade_pose, std::clamp(fade / fade_length, 0.f, 1.f), out);
    }
  }

}  // namespace other
