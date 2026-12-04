/**
 * \file scripting/game_time.hpp
 * the clock as a script reads it. the scene has a time of its own, which runs by its time
 * scale, and the engine has the real one. C#'s Time and the 'time' device both ask here
 **/
#ifndef OTHERLIB_SCRIPTING_GAME_TIME_HPP
#define OTHERLIB_SCRIPTING_GAME_TIME_HPP

#include "core/defines.hpp"

namespace other {

  class driver;
  class scene;

  namespace game_time {

    /// how long the frame took. host may be none, as in a test with no driver: 0 then
    double real_delta(const driver* host);
    /// what the scene's scripts are told the frame took: the real length by the scene's
    ///  time scale while it plays, and the real length when no scene does
    double delta(const driver* host, const scene* active);
    /// how long one step of physics is. it is the config's, and is not changed while the
    ///  engine runs
    double fixed_step();
    /// the scene's own clock: 0 as it begins to play, and moved by what it is told
    double scene_time(const scene* active);
    /// the frames' real lengths added up since the engine's loop began, and how many
    double elapsed(const driver* host);
    uint64_t frame_count(const driver* host);

    /// the scene's time scale. 1 when no scene is there to have one
    double scale(const scene* active);
    /// false when there is no scene, it is not playing, or the number is outside 0 to
    ///  scene::kMaxTimeScale: a scale is the playing scene's, and Stop puts it back
    bool set_scale(scene* active, double wanted);
    bool paused(const scene* active);
    bool set_paused(scene* active, bool held);

  }  // namespace game_time
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_GAME_TIME_HPP
