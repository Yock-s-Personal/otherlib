/**
 * \file renderer/frame_binding_registry.cpp
 **/
#include "renderer/frame_binding_registry.hpp"

namespace other {

  void frame_binding_registry::register_per_frame(resource_tag tag, per_frame_producer_fn producer) {
    add(tag, std::move(producer), false);
  }

  void frame_binding_registry::register_per_view(resource_tag tag, per_frame_producer_fn producer) {
    add(tag, std::move(producer), true);
  }

  const frame_producer* frame_binding_registry::find(resource_tag tag) const {
    auto itr = producers.find(tag);
    if (itr == producers.end()) {
      return nullptr;
    }
    return &itr->second;
  }

  void frame_binding_registry::add(resource_tag tag, per_frame_producer_fn producer, const bool every_view) {
    if (auto itr = producers.find(tag); itr != producers.end()) {
      CORE_LOG_ERROR("Tag already registered! {}", tag.value());
      return;
    }
    auto [itr, success] = producers.emplace(tag, frame_producer{ .fill = std::move(producer), .every_view = every_view });
    OTHER_ASSERT(success, "Failed to insert binder for tag {}", tag.value());
  }

}  // namespace other