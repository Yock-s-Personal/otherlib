/**
 * \file model/animation_limits.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_ANIMATION_LIMITS_HPP
#define OTHER_RENDERER_MODEL_ANIMATION_LIMITS_HPP

#include <cstddef>

namespace other {

  /// the most joints a skeleton keeps; the MAX_BONES shader define derives from this
  constexpr inline size_t kMaxBones = 100;

}  // namespace other

#endif  // OTHER_RENDERER_MODEL_ANIMATION_LIMITS_HPP
