/**
 * \file ui/item_probe.cpp
 **/
#include "ui/item_probe.hpp"

#include <string>
#include <vector>

#include <imgui/imgui.h>

namespace other {
  namespace ui {
    namespace {

      struct noted {
        std::string label;
        ImVec2 min;
        ImVec2 max;
        int32_t frame = 0;
      };

      bool noting = false;
      /// built the first time it is asked for: a container with static storage would be
      ///  built before the arena is there
      ostd::vector<noted>& items() {
        static ostd::vector<noted> noted_items;
        return noted_items;
      }

    }  // namespace

    void note_items(bool on) {
      noting = on;
      if (!noting) {
        items().clear();
      }
    }

    bool noting_items() {
      return noting;
    }

    void note_item(const std::string_view label) {
      if (!noting) {
        return;
      }
      /// kept until the frame after the next
      const int32_t frame = ImGui::GetFrameCount();
      std::erase_if(items(), [frame](const noted& item) -> bool { return item.frame < frame - 1; });
      items().push_back({ .label = std::string{ label }, .min = ImGui::GetItemRectMin(), .max = ImGui::GetItemRectMax(), .frame = frame });
    }

    bool noted_item(const std::string_view label, int32_t which, float* out_rectangle) {
      if (which < 0) {
        return false;
      }
      /// the last frame that is whole: the one being drawn may not have reached the item
      const int32_t frame = ImGui::GetFrameCount() - 1;
      for (const noted& item : items()) {
        if (item.frame != frame || item.label != label) {
          continue;
        }
        if (which-- == 0) {
          out_rectangle[0] = item.min.x;
          out_rectangle[1] = item.min.y;
          out_rectangle[2] = item.max.x;
          out_rectangle[3] = item.max.y;
          return true;
        }
      }
      return false;
    }

  }  // namespace ui
}  // namespace other
