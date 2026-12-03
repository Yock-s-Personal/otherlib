/**
 * \file object/component_needs.hpp
 * what a component cannot do without on its object. where a script or the editor adds a
 * component, what it needs is added with it, and one that another needs is not taken off
 * while it is needed. code that adds a component itself is given nothing more
 **/
#ifndef OTHER_SCENE_OBJECT_COMPONENT_NEEDS_HPP
#define OTHER_SCENE_OBJECT_COMPONENT_NEEDS_HPP

#include "core/defines.hpp"

namespace other {

  class scene;

  /// a list of the components one needs
  template <typename... Ts>
  struct needs {};

  /// said for a component beside it, by a specialisation:
  ///
  ///    template <>
  ///    struct component_needs<physics_joint_component> {
  ///      using needed = needs<physics_component>;
  ///    };
  ///
  ///  one that has something to do to what it brought in says that too, and it is done
  ///  once, when the component is added and everything it needs is there:
  ///
  ///      static void set_up(scene& in, natural_t object);
  template <typename T>
  struct component_needs {
    using needed = needs<>;
  };

}  // namespace other

#endif  // OTHER_SCENE_OBJECT_COMPONENT_NEEDS_HPP
