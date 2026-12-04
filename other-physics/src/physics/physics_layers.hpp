/**
 * \file physics/physics_layers.hpp
 **/
#ifndef OTHER_PHYSICS_PHYSICS_PHYSICS_LAYERS_HPP
#define OTHER_PHYSICS_PHYSICS_PHYSICS_LAYERS_HPP

#include <array>
#include <span>
#include <string>
#include <string_view>

#include "core/defines.hpp"

namespace other {

  /// the layers a project names and which of them collide. a body is in any number of
  ///  them, a bit of a mask for each: bit n is the nth layer named
  class physics_layers {
   public:
    constexpr static inline size_t kMaxLayers = 32;
    constexpr static inline std::string_view kDefaultLayer = "default";
    constexpr static inline uint32_t kEveryLayer = ~0u;

    struct layer {
      std::string name;
      /// the layers it collides with. two collide when neither leaves the other out
      uint32_t collides = kEveryLayer;

      bool operator==(const layer&) const = default;
    };

    /// what a project that names none has: one layer, which collides with itself
    physics_layers() {
      add(kDefaultLayer);
    }

    /// none at all, for whoever names its own
    static physics_layers none() {
      physics_layers made;
      made.named = 0;
      made.layers[0] = {};
      return made;
    }

    /// false when there are 32 already, the name is empty or a layer has it
    bool add(const std::string_view name, const uint32_t collides = kEveryLayer) {
      if (named == kMaxLayers || name.empty() || bit_of(name).has_value()) {
        return false;
      }
      layers[named] = layer{ .name = std::string{ name }, .collides = collides };
      ++named;
      return true;
    }

    void set_collides(const size_t index, const uint32_t collides) {
      OTHER_ASSERT(index < named, "Physics layer {} is not one of the {} there are.", index, named);
      layers[index].collides = collides;
    }

    size_t count() const { return named; }
    std::span<const layer> all() const { return std::span<const layer>{ layers.data(), named }; }

    /// every layer there is, as a mask
    uint32_t known() const {
      return named == kMaxLayers ? kEveryLayer : ((1u << named) - 1u);
    }

    /// the layer's bit; nothing for a name no layer has
    opt<uint32_t> bit_of(const std::string_view name) const {
      for (size_t i = 0; i < named; ++i) {
        if (layers[i].name == name) {
          return 1u << i;
        }
      }
      return std::nullopt;
    }

    /// what a body in these layers collides with: everything any of them does
    uint32_t collides_of(const uint32_t in) const {
      uint32_t collides = 0;
      for (size_t i = 0; i < named; ++i) {
        if ((in & (1u << i)) != 0) {
          collides |= layers[i].collides;
        }
      }
      return collides;
    }

    bool operator==(const physics_layers& other) const {
      return named == other.named && std::ranges::equal(all(), other.all());
    }

   private:
    std::array<layer, kMaxLayers> layers = {};
    size_t named = 0;
  };

}  // namespace other

#endif  // OTHER_PHYSICS_PHYSICS_PHYSICS_LAYERS_HPP
