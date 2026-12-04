/**
 * \file scripting/script_waits.cpp
 **/
#include "scripting/script_waits.hpp"

#include <algorithm>
#include <cmath>

#include "core/profiler.hpp"
#include "data-structures/std_container.hpp"

#include "script/scripting_environment.hpp"

namespace other {
  namespace script_waits {
    namespace {

      struct wait {
        natural_t id = 0;
        double left = 0.0;
        /// 0 for one that is called once
        double every = 0.0;
        bool repeats = false;
        bool unscaled = false;
        /// begun while a scene played: gone when the play ends
        bool of_play = false;
        bool gone = false;
        fire_fn fire;
        frame_fn frame;
      };

      struct waits_state {
        ostd::vector<wait> waits;
        natural_t last_id = 0;
        bool playing = false;
        uint32_t advancing = 0;
        program_caller caller;
      };

      /// built on first use: the arena is not there before main
      waits_state& state() {
        static waits_state kept;
        return kept;
      }

      wait* find(const natural_t id) {
        const auto found = std::ranges::find(state().waits, id, &wait::id);
        return found != state().waits.end() ? &*found : nullptr;
      }

      /// C#'s list is told by name. nothing is there to tell where no scripts run
      template <typename... Args>
      void tell_managed(const std::string_view method, Args... args) {
        if (subsystem<scripting_environment>::inert) {
          return;
        }
        if (auto* env = subsystem<scripting_environment>::get(); env != nullptr) {
          env->call_static_dotnet_method<int32_t>("Other.Core.Timers", method, args...);
        }
      }

      void sweep() {
        if (state().advancing == 0) {
          std::erase_if(state().waits, [](const wait& one) -> bool { return one.gone; });
        }
      }

      natural_t add(wait made) {
        made.id = ++state().last_id;
        made.of_play = state().playing;
        const natural_t id = made.id;
        state().waits.push_back(std::move(made));
        return id;
      }

    }  // namespace

    natural_t after(const double seconds, const bool repeats, const bool unscaled, fire_fn fire) {
      if (!(seconds >= 0.0) || !std::isfinite(seconds) || !fire) {
        return 0;
      }
      return add({ .left = seconds, .every = seconds, .repeats = repeats, .unscaled = unscaled, .fire = std::move(fire) });
    }

    natural_t each_frame(frame_fn told) {
      if (!told) {
        return 0;
      }
      return add({ .frame = std::move(told) });
    }

    bool cancel(const natural_t id) {
      wait* found = id != 0 ? find(id) : nullptr;
      if (found == nullptr || found->gone) {
        return false;
      }
      found->gone = true;
      sweep();
      return true;
    }

    size_t waiting() {
      return static_cast<size_t>(std::ranges::count(state().waits, false, &wait::gone));
    }

    void advance(const double scene_delta, const double real_delta, const bool playing) {
      PROFILE_SECTION_VERBOSE("script_waits::advance");
      state().playing = playing;
      if (state().waits.empty()) {
        return;
      }

      /// by id and not by place: a call may begin a wait, which moves the list
      struct due_wait {
        natural_t id = 0;
        double left = 0.0;
      };
      ostd::vector<due_wait> due;
      ostd::vector<natural_t> frames;
      for (wait& one : state().waits) {
        if (one.gone) {
          continue;
        }
        if (one.frame) {
          frames.push_back(one.id);
          continue;
        }
        one.left -= one.unscaled ? real_delta : scene_delta;
        if (one.left <= 0.0) {
          due.push_back({ .id = one.id, .left = one.left });
        }
      }
      std::ranges::stable_sort(due, {}, &due_wait::left);

      ++state().advancing;
      for (const due_wait& now : due) {
        wait* one = find(now.id);
        if (one == nullptr || one->gone) {
          continue;
        }
        if (one->repeats) {
          /// once a frame at most: a frame longer than the wait does not call it twice
          one->left = std::max(one->left + one->every, 0.0);
        } else {
          one->gone = true;
        }
        /// a copy: the call may begin a wait, and the list moves
        const fire_fn fire = one->fire;
        const bool keep = fire();
        if (!keep) {
          if (wait* still = find(now.id); still != nullptr) {
            still->gone = true;
          }
        }
      }
      if (playing) {
        for (const natural_t id : frames) {
          const wait* one = find(id);
          if (one == nullptr || one->gone) {
            continue;
          }
          const frame_fn told = one->frame;
          told(scene_delta);
        }
      }
      --state().advancing;
      sweep();
    }

    void pump(const double scene_delta, const double real_delta, const bool playing) {
      advance(scene_delta, real_delta, playing);
      tell_managed("Pump", scene_delta, real_delta, static_cast<int32_t>(playing ? 1 : 0));
    }

    void begin_play() {
      state().playing = true;
      tell_managed("BeginPlay");
    }

    void end_play() {
      PROFILE_SECTION("script_waits::end_play");
      state().playing = false;
      for (wait& one : state().waits) {
        one.gone = one.gone || one.of_play;
      }
      sweep();
      tell_managed("EndPlay");
    }

    void clear() {
      for (wait& one : state().waits) {
        one.gone = true;
      }
      state().playing = false;
      sweep();
    }

    void call_program_functions_with(program_caller caller) {
      state().caller = std::move(caller);
    }

    bool call_program_function(const std::string_view name) {
      return state().caller && state().caller(name);
    }

  }  // namespace script_waits
}  // namespace other
