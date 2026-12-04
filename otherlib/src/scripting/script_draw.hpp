/**
 * \file scripting/script_draw.hpp
 *
 * the shapes a script draws for one frame: where they go, and the three that are asked
 * of an object. every script language asks these and nothing of its own
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_DRAW_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_DRAW_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"

#include "renderer/debug_draw.hpp"

namespace other {

  class render_stream;

  namespace detail {

    /// a script's shapes go to the streams of the driver's renderer. where there is no
    ///  driver, which is the test suite, streams can be put in their place; nothing gives
    ///  the renderer's back
    void set_draw_streams_for_bindings(render_stream* streams);

  }  // namespace detail

  namespace script_draw {

    /// DrawTarget in C#: in the scene, or in the editor's debug view, on top of the
    ///  picture or behind what the scene has in front
    constexpr uint32_t kScene = 0;
    constexpr uint32_t kDebug = 1;
    constexpr uint32_t kDebugOccluded = 2;

    enum class drawn : uint8_t {
      YES,
      /// nothing to draw it with or from yet: no such view here, a model still loading
      NOTHING,
      NO_SCENE,
      NO_OBJECT,
      NO_COMPONENT,
    };

    /// what a shape is drawn with. it draws nothing where the view asked for is not there
    debug_draw sink(uint32_t target);

    /// the object's model as it is posed this frame, placed by the matrix
    drawn mesh(natural_t object, const glm::mat4& placed, const glm::vec4& tint, bool wireframe, uint32_t target);
    /// the grid the object's component describes, where the object is
    drawn grid(natural_t object, uint32_t target);
    /// what the object's camera sees, in the picture a game is drawn in
    drawn frustum(natural_t camera_object, const glm::vec4& color, uint32_t target);

  }  // namespace script_draw
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_DRAW_HPP
