/**
 * \file renderer/reflection_probes.cpp
 **/
#include "renderer/reflection_probes.hpp"

#include <algorithm>

namespace other {

  glm::vec3 probe_face_direction(const uint32_t face) {
    switch (face) {
      case 0: return { 1.f, 0.f, 0.f };
      case 1: return { -1.f, 0.f, 0.f };
      case 2: return { 0.f, 1.f, 0.f };
      case 3: return { 0.f, -1.f, 0.f };
      case 4: return { 0.f, 0.f, 1.f };
      default: return { 0.f, 0.f, -1.f };
    }
  }

  void probe_slots::place(const std::span<const probe_source> probes) {
    /// a cube whose probe is gone is free, and the one being drawn is not drawn on
    for (uint32_t i = 0; i < kMostProbes; ++i) {
      slot& held = slots[i];
      if (held.object == 0) {
        continue;
      }
      const bool there = std::ranges::any_of(probes, [&held](const probe_source& probe) -> bool { return probe.object == held.object; });
      if (!there) {
        held = {};
        if (drawing == i) {
          drawing = kMostProbes;
        }
      }
    }

    unplaced = 0;
    for (const probe_source& probe : probes) {
      if (probe.object == 0) {
        continue;
      }
      auto found = std::ranges::find_if(slots, [&probe](const slot& held) -> bool { return held.object == probe.object; });
      if (found == slots.end()) {
        found = std::ranges::find_if(slots, [](const slot& held) -> bool { return held.object == 0; });
        if (found == slots.end()) {
          ++unplaced;
          continue;
        }
        *found = { .object = probe.object, .source = probe, .asked = probe.asked, .wanted = true };
        continue;
      }
      /// drawn again from where it is now, or because it was asked to be
      if (probe.place != found->source.place || probe.half_size != found->source.half_size || probe.asked != found->asked) {
        found->wanted = true;
        found->asked = probe.asked;
      }
      found->source = probe;
    }
  }

  void probe_slots::list_lit() {
    lit_count = 0;
    for (uint32_t i = 0; i < kMostProbes; ++i) {
      const slot& held = slots[i];
      if (held.object == 0 || !held.made) {
        continue;
      }
      lit[lit_count++] = {
        .place_fade = glm::vec4(held.source.place, std::max(held.source.fade, 0.f)),
        .half_size_slot = glm::vec4(glm::max(held.source.half_size, glm::vec3(1e-3f)), static_cast<float>(i)),
        .from_intensity = glm::vec4(held.drawn_from, std::max(held.source.intensity, 0.f)),
      };
    }
  }

  probe_face probe_slots::next_face(const std::span<const probe_source> probes, const uint64_t loaded) {
    place(probes);

    /// what was drawn before the renderer took in the last of what was loading is drawn
    ///  again, once it has taken in nothing more for a while
    if (loaded != loaded_seen) {
      loaded_seen = loaded;
      still_frames = 0;
      settled = false;
    } else if (!settled && ++still_frames >= kProbeStillFrames) {
      settled = true;
      for (slot& held : slots) {
        held.wanted = held.object != 0;
      }
      drawing = kMostProbes;
    }

    if (drawing < kMostProbes && slots[drawing].wanted) {
      /// moved or asked for while it was being drawn: begun again
      drawing = kMostProbes;
    }
    if (drawing == kMostProbes && settled) {
      for (uint32_t i = 0; i < kMostProbes; ++i) {
        if (slots[i].object != 0 && slots[i].wanted) {
          drawing = i;
          face = 0;
          slots[i].wanted = false;
          break;
        }
      }
    }

    list_lit();
    if (drawing == kMostProbes) {
      return {};
    }
    return { .active = true, .slot = drawing, .face = face, .last = face + 1 == kProbeFaces, .place = slots[drawing].source.place };
  }

  void probe_slots::face_drawn() {
    if (drawing == kMostProbes) {
      return;
    }
    if (++face < kProbeFaces) {
      return;
    }
    slots[drawing].made = true;
    slots[drawing].drawn_from = slots[drawing].source.place;
    drawing = kMostProbes;
    face = 0;
  }

  void probe_slots::forget() {
    for (slot& held : slots) {
      held.made = false;
      held.wanted = held.object != 0;
    }
    drawing = kMostProbes;
    face = 0;
    lit_count = 0;
  }

}  // namespace other
