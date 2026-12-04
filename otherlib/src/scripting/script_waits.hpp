/**
 * \file scripting/script_waits.hpp
 * what Lua and a program wait for: a call after some seconds, a call every so often and a
 * call each frame. the scene's time is what is counted unless a wait says the real one,
 * so a paused scene holds its waits. C# keeps its own list and is pumped from here
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_WAITS_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_WAITS_HPP

#include <functional>
#include <string_view>

#include "core/defines.hpp"

namespace other {
  namespace script_waits {

    /// what a wait calls when it is due. false ends one that repeats
    using fire_fn = std::function<bool()>;
    using frame_fn = std::function<void(double)>;
    /// calls a function of the project's program by its name. false when there is none
    using program_caller = std::function<bool(std::string_view)>;

    /// 0 when seconds is below 0 or not a number. one that repeats is due again that
    ///  long after it was due, and at most once a frame
    natural_t after(double seconds, bool repeats, bool unscaled, fire_fn fire);
    /// called each frame a scene plays, with the scene's delta
    natural_t each_frame(frame_fn told);
    bool cancel(natural_t wait);
    size_t waiting();

    /// counts the frame and calls what is due, the longest overdue first. what a call
    ///  begins waits for the next frame at the soonest
    void advance(double scene_delta, double real_delta, bool playing);
    /// advance, and then C#'s own timers, coroutines and posted calls
    void pump(double scene_delta, double real_delta, bool playing);
    /// a play begins: what waits from now until end_play is the play's, here and in C#
    void begin_play();
    /// ends every wait that was begun while a scene played, here and in C#
    void end_play();
    /// ends every wait there is. for tests, which share the one list
    void clear();

    void call_program_functions_with(program_caller caller);
    bool call_program_function(std::string_view name);

  }  // namespace script_waits
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_WAITS_HPP
