/**
 * \file ui/inspector_widgets.cpp
 **/
#include "ui/inspector_widgets.hpp"

#include <string>

#include <imgui/imgui_internal.h>

#include "theme/colors.hpp"
#include "ui/item_probe.hpp"
#include "ui/ui_helpers.hpp"
#include "ui/unicode.hpp"

#include "asset/asset_handler.hpp"
#include "imgui.h"

namespace other {
  namespace ui {
    namespace inspector {

      void draw_object_header(const std::string_view object_name, natural_t object_id, const glm::vec4& icon_color) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float avail_w = ImGui::GetContentRegionAvail().x;

        /// background
        ImVec2 header_min = cursor;
        ImVec2 header_max = { cursor.x + avail_w, cursor.y + kObjectHeaderHeight };
        dl->AddRectFilled(header_min, header_max, colors::to_im_col(colors::inspector::kObjectHeaderBG), 0.f);

        /// icon square
        /// \todo replace with texture icon?
        float icon_x = cursor.x + kInnerPadding;
        float icon_y = cursor.y + (kObjectHeaderHeight - kIconSize) * 0.5f;
        dl->AddRectFilled(
          { icon_x, icon_y },
          { icon_x + kIconSize, icon_y + kIconSize },
          colors::to_im_col(icon_color),
          4.f);

        /// object name
        float text_x = icon_x + kIconSize + 8.f;
        float text_y = cursor.y + (kObjectHeaderHeight - ImGui::GetFontSize()) * 0.5f;
        dl->AddText({ text_x, text_y }, colors::to_im_col(colors::inspector::kObjectName), object_name.data());

        /// object id (right-aligned)
        std::string id_str = std::format("#0x{:04X}", object_id);
        float id_w = ImGui::CalcTextSize(id_str.c_str()).x;
        float id_x = cursor.x + avail_w - kInnerPadding - id_w;
        dl->AddText({ id_x, text_y }, colors::to_im_col(colors::inspector::kObjectID), id_str.c_str());

        /// separator line
        dl->AddLine(
          { cursor.x, header_max.y },
          { cursor.x + avail_w, header_max.y },
          colors::to_im_col(colors::inspector::kBorder));

        ImGui::Dummy({ avail_w, kObjectHeaderHeight + 1.f });
      }

      bool draw_object_header_editable(char* name_buf, uint32_t buf_size, natural_t object_id, const glm::vec4& icon_color) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float avail_w = ImGui::GetContentRegionAvail().x;

        /// background
        ImVec2 header_min = cursor;
        ImVec2 header_max = { cursor.x + avail_w, cursor.y + kObjectHeaderHeight };
        dl->AddRectFilled(header_min, header_max, colors::to_im_col(colors::inspector::kObjectHeaderBG), 0.f);

        /// icon square
        float icon_x = cursor.x + kInnerPadding;
        float icon_y = cursor.y + (kObjectHeaderHeight - kIconSize) * 0.5f;
        dl->AddRectFilled(
          { icon_x, icon_y },
          { icon_x + kIconSize, icon_y + kIconSize },
          colors::to_im_col(icon_color),
          4.f);

        /// object id label (right side, drawn first so we know remaining width)
        std::string id_str = std::format("#0x{:04X}", object_id);
        float id_w = ImGui::CalcTextSize(id_str.c_str()).x;
        float id_x = cursor.x + avail_w - kInnerPadding - id_w;
        float text_y = cursor.y + (kObjectHeaderHeight - ImGui::GetFontSize()) * 0.5f;
        dl->AddText({ id_x, text_y }, colors::to_im_col(colors::inspector::kObjectID), id_str.c_str());

        /// editable name field
        float name_x = icon_x + kIconSize + 8.f;
        float name_w = id_x - name_x - 8.f;
        float name_y = cursor.y + (kObjectHeaderHeight - ImGui::GetFrameHeight()) * 0.5f;

        ImGui::SetCursorScreenPos({ name_x, name_y });
        ImGui::PushItemWidth(name_w);
        {
          scoped_color bg(ImGuiCol_FrameBg, colors::rgba_to_imvec4(colors::inspector::kObjectHeaderBG));
          scoped_color text(ImGuiCol_Text, colors::rgba_to_imvec4(colors::inspector::kObjectName));
          scoped_color border(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
          scoped_style frame_padding(ImGuiStyleVar_FramePadding, ImVec2(2.f, 2.f));

          bool changed = ImGui::InputText("##obj-name", name_buf, buf_size, ImGuiInputTextFlags_EnterReturnsTrue);
          ImGui::PopItemWidth();

          /// separator line
          dl->AddLine(
            { cursor.x, header_max.y },
            { cursor.x + avail_w, header_max.y },
            colors::to_im_col(colors::inspector::kBorder));

          /// advance cursor past the header
          ImGui::SetCursorScreenPos({ cursor.x, header_max.y + 1.f });

          return changed;
        }
      }

      /// internal stack to track open/closed state per section
      static bool s_component_section_open = false;
      /// what the next section is to be, said by set_next_component_section_open
      static opt<bool> s_next_section_open = std::nullopt;

      bool begin_component_section(const std::string_view component_name, const glm::vec4& color, component_section_flags flags, bool* out_remove_requested) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const glm::vec4 dot_color = color;

        ImGui::PushID(component_name.data());

        /// header background - use invisible button for click detection
        ImVec2 header_min = cursor;
        ImVec2 header_max = { cursor.x + avail_w, cursor.y + kComponentHeaderHeight };

        bool hovered = ImGui::IsMouseHoveringRect(header_min, header_max);
        ImU32 header_bg = colors::to_im_col(hovered ? colors::inspector::kComponentHeaderHover : colors::inspector::kComponentHeaderBG);
        dl->AddRectFilled(header_min, header_max, header_bg);

        /// component dot
        float dot_cx = cursor.x + kInnerPadding;
        float dot_cy = cursor.y + kComponentHeaderHeight * 0.5f;
        draw_filled_circle(dl, { dot_cx, dot_cy }, kComponentDotRadius, colors::to_im_col(dot_color));

        /// component name text
        float text_x = dot_cx + kComponentDotRadius + 8.f;
        float text_y = cursor.y + (kComponentHeaderHeight - ImGui::GetFontSize()) * 0.5f;
        dl->AddText({ text_x, text_y }, colors::to_im_col(colors::inspector::kComponentHeaderText), component_name.data());

        /// modified marker (right side)
        if (flags.modified) {
          std::string mod_text_str = std::string(unicode::kStatusDot) + " modified";
          const char* mod_text = mod_text_str.c_str();

          float mod_w = ImGui::CalcTextSize(mod_text).x;
          float mod_x = cursor.x + avail_w - kInnerPadding - mod_w;
          dl->AddText({ mod_x, text_y }, colors::to_im_col(colors::inspector::kModifiedMarker), mod_text);
        }

        /// remove button (right side, before modified marker)
        if (flags.removable && out_remove_requested) {
          float btn_x = cursor.x + avail_w - kInnerPadding - (flags.modified ? 80.f : 0.f) - 16.f;
          float btn_y = cursor.y + (kComponentHeaderHeight - 12.f) * 0.5f;
          ImGui::SetCursorScreenPos({ btn_x, btn_y });
          ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
          ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors::rgba_to_imvec4(colors::inspector::kComponentHeaderHover));
          ImGui::PushStyleColor(ImGuiCol_Text, colors::rgba_to_imvec4(colors::inspector::kResetButton));
          if (ImGui::SmallButton("x")) {
            *out_remove_requested = true;
          }
          /// for a tool that points at it from outside
          if (noting_items()) {
            note_item(std::format("remove:{}", component_name));
          }
          ImGui::PopStyleColor(3);
        }

        /// click to toggle
        ImGui::SetCursorScreenPos(header_min);
        std::string btn_id = std::format("##comp_hdr_{}", component_name);
        if (ImGui::InvisibleButton(btn_id.c_str(), { avail_w, kComponentHeaderHeight })) {
          /// toggle stored in ImGui internal storage
          ImGuiStorage* storage = ImGui::GetStateStorage();
          ImGuiID state_id = ImGui::GetID("##comp_open");
          bool was_open = storage->GetBool(state_id, true);
          storage->SetBool(state_id, !was_open);
        }

        /// check open state
        {
          ImGuiStorage* storage = ImGui::GetStateStorage();
          ImGuiID state_id = ImGui::GetID("##comp_open");
          if (s_next_section_open.has_value()) {
            storage->SetBool(state_id, *s_next_section_open);
            s_next_section_open.reset();
          }
          s_component_section_open = storage->GetBool(state_id, true);
        }

        /// separator below header
        dl->AddLine(
          { cursor.x, header_max.y },
          { cursor.x + avail_w, header_max.y },
          colors::to_im_col(colors::inspector::kComponentSeparator));

        /// advance cursor past header
        ImGui::SetCursorScreenPos({ cursor.x, header_max.y + 1.f });

        if (s_component_section_open) {
          /// push body background color
          ImGui::PushStyleColor(ImGuiCol_ChildBg, colors::rgba_to_imvec4(colors::inspector::kComponentBody));

          /// begin a region for the body contents
          /// using small vertical padding
          shift_cursor_y(2.f);
          // shift_cursor_x(kInnerPadding);
        }

        return s_component_section_open;
      }

      void end_component_section() {
        if (s_component_section_open) {
          shift_cursor_y(4.f);
          ImGui::PopStyleColor();  /// kComponentBody
        }
        ImGui::PopID();
      }

      namespace {

        /// the row being drawn, kept only while items are noted: where its field is, is
        ///  then noted under "row:" and its label when the row ends
        std::string s_noted_row;
        /// what the labels of rows are written in while rows are marked
        opt<glm::vec4> s_label_color = std::nullopt;

      }  // namespace

      void begin_property_row(const std::string_view label, float label_width) {
        ImGui::PushID(label.data());
        if (noting_items()) {
          s_noted_row = std::format("row:{}", label);
        }

        /// property row is a horizontal group: label on left, fields on right
        const float avail_w = ImGui::GetContentRegionAvail().x;

        /// clamp label width: at least kPropertyLabelMinWidth
        float effective_label_w = label_width;
        float max_label_w = avail_w * 0.55f;
        if (effective_label_w > max_label_w) {
          effective_label_w = max_label_w;
        }
        if (effective_label_w < kPropertyLabelMinWidth) {
          effective_label_w = kPropertyLabelMinWidth;
        }

        float field_region_w = avail_w - effective_label_w - kInnerPadding;
        if (field_region_w > kFieldMaxWidth) {
          field_region_w = kFieldMaxWidth;
        }

        /// label - clipped to the label column so long names don't bleed into fields
        {
          scoped_color text_col(ImGuiCol_Text,
                                s_label_color.has_value() ? ImVec4{ s_label_color->r, s_label_color->g, s_label_color->b, s_label_color->a } : colors::rgba_to_imvec4(colors::inspector::kPropertyLabel));
          ImGui::AlignTextToFramePadding();

          const ImVec2 cursor = ImGui::GetCursorScreenPos();
          const float clip_right = cursor.x + effective_label_w - kFieldGap;
          ImGui::PushClipRect(cursor, ImVec2(clip_right, cursor.y + ImGui::GetFrameHeight()), true);
          ImGui::Text("%s", label.data());
          ImGui::PopClipRect();
        }

        /// same line, then offset to field column
        ImGui::SameLine(effective_label_w);
        ImGui::PushItemWidth(field_region_w);
      }

      void set_property_label_color(const glm::vec4* color) {
        s_label_color = color != nullptr ? opt<glm::vec4>{ *color } : std::nullopt;
      }

      void end_property_row() {
        if (noting_items()) {
          note_item(s_noted_row);
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
      }

      static void push_field_style(const glm::vec4* axis_color = nullptr) {
        ImGui::PushStyleColor(ImGuiCol_FrameBg, colors::rgba_to_imvec4(colors::inspector::kFieldBG));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, colors::rgba_to_imvec4(colors::inspector::kFieldBG));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, colors::rgba_to_imvec4(colors::inspector::kFieldBG));
        ImGui::PushStyleColor(ImGuiCol_Border, colors::rgba_to_imvec4(colors::inspector::kFieldBorder));
        ImGui::PushStyleColor(ImGuiCol_Text, colors::rgba_to_imvec4(colors::inspector::kPropertyValueText));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.f, (kFieldHeight - ImGui::GetFontSize()) * 0.5f));
      }

      static void pop_field_style() {
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(5);
      }

      /// draw colored left-border accent on the last drawn item
      static void draw_axis_accent(const glm::vec4& axis_color) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 item_min = ImGui::GetItemRectMin();
        ImVec2 item_max = ImGui::GetItemRectMax();
        dl->AddRectFilled({ item_min.x, item_min.y }, { item_min.x + 2.f, item_max.y }, colors::to_im_col(axis_color), 3.f, ImDrawFlags_RoundCornersLeft);
      }

      /// draw focused border accent on the last drawn item if active
      static void draw_focus_border_if_active() {
        if (ImGui::IsItemActive()) {
          ImDrawList* dl = ImGui::GetWindowDrawList();
          ImVec2 item_min = ImGui::GetItemRectMin();
          ImVec2 item_max = ImGui::GetItemRectMax();
          dl->AddRect(item_min, item_max, colors::to_im_col(colors::inspector::kFieldBorderFocused), 3.f);
        }
      }

      bool drag_float_field(const char* id, float& value, float speed, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragFloat(id, &value, speed, 0.f, 0.f, "%.2f");
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_int8_field(const char* id, int8_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_S8, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_uint8_field(const char* id, uint8_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_U8, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_int16_field(const char* id, int16_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_S16, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_uint16_field(const char* id, uint16_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_U16, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_int32_field(const char* id, int32_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_S32, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_uint32_field(const char* id, uint32_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_U32, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_int64_field(const char* id, int64_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_S64, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool drag_uint64_field(const char* id, uint64_t& value, const glm::vec4* axis_color) {
        push_field_style(axis_color);
        bool changed = ImGui::DragScalar(id, ImGuiDataType_U64, &value, 1.f, nullptr, nullptr);
        if (axis_color) {
          draw_axis_accent(*axis_color);
        }
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      bool input_text_field(const char* id, char* buf, uint32_t buf_size) {
        push_field_style();
        bool changed = ImGui::InputText(id, buf, buf_size);
        draw_focus_border_if_active();
        pop_field_style();
        return changed;
      }

      void display_text_field(const char* id, const std::string_view text) {
        push_field_style();
        ImGui::PushStyleColor(ImGuiCol_Text, colors::rgba_to_imvec4(colors::inspector::kPropertyValueText));
        ImGui::BeginDisabled();
        /// use a disabled input text as a read-only display
        char buf[256];
        std::strncpy(buf, text.data(), sizeof(buf));
        buf[sizeof(buf) - 1] = '\0';
        ImGui::InputText(id, buf, sizeof(buf), ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();
        ImGui::PopStyleColor();
        pop_field_style();
      }

      bool inspector_checkbox(const char* id, bool& value) {
        ImGui::PushStyleColor(ImGuiCol_CheckMark, colors::rgba_to_imvec4(colors::kCheckMark));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, colors::rgba_to_imvec4(colors::inspector::kFieldBG));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, colors::rgba_to_imvec4(colors::inspector::kFieldBG));
        ImGui::PushStyleColor(ImGuiCol_Border, colors::rgba_to_imvec4(colors::inspector::kFieldBorder));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);

        bool changed = ImGui::Checkbox(id, &value);

        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(4);
        return changed;
      }

      namespace detail {

        template <size_t N, typename T>
        bool property_vecn(const std::string_view label, glm::vec<N, T>& value, float speed) {
          bool changed = false;
          /// vec4 rendered as 4 fields (xyz + w)
          inspector::begin_property_row(label);
          const float field_w = (ImGui::GetContentRegionAvail().x - inspector::kFieldGap * 3.f) / 4.f;
          ImGui::PushItemWidth(field_w);
          {
            std::string xid = std::format("##{}_x", label);
            changed |= inspector::drag_float_field(xid.c_str(), value.x, 0.1f, &colors::inspector::kVecFieldX);
          }
          ImGui::SameLine(0.f, inspector::kFieldGap);
          {
            std::string yid = std::format("##{}_y", label);
            changed |= inspector::drag_float_field(yid.c_str(), value.y, 0.1f, &colors::inspector::kVecFieldY);
          }
          if constexpr (N > 2) {
            ImGui::SameLine(0.f, inspector::kFieldGap);
            {
              std::string zid = std::format("##{}_z", label);
              changed |= inspector::drag_float_field(zid.c_str(), value.z, 0.1f, &colors::inspector::kVecFieldZ);
            }
          }
          if constexpr (N > 3) {
            ImGui::SameLine(0.f, inspector::kFieldGap);
            {
              std::string wid = std::format("##{}_w", label);
              changed |= inspector::drag_float_field(wid.c_str(), value.w, 0.1f, &colors::inspector::kVecFieldW);
            }
          }
          ImGui::PopItemWidth();
          inspector::end_property_row();
          return changed;
        }

        template <size_t N, typename T>
        void property_vecn_readonly(const std::string_view label, const glm::vec<N, T>& value, float speed) {
          begin_property_row(label);

          const float field_w = (ImGui::GetContentRegionAvail().x - kFieldGap * 2.f) / 3.f;
          ImGui::PushItemWidth(field_w);

          push_field_style(&colors::inspector::kVecFieldX);
          ImGui::BeginDisabled();
          float x = value.x;
          ImGui::DragFloat(std::format("##{}:x", label).c_str(), &x, 0.f, 0.f, 0.f, "%.2f");
          draw_axis_accent(colors::inspector::kVecFieldX);
          ImGui::EndDisabled();
          pop_field_style();

          ImGui::SameLine(0.f, kFieldGap);
          push_field_style(&colors::inspector::kVecFieldY);
          ImGui::BeginDisabled();
          float y = value.y;
          ImGui::DragFloat(std::format("##{}:y", label).c_str(), &y, 0.f, 0.f, 0.f, "%.2f");
          draw_axis_accent(colors::inspector::kVecFieldY);
          ImGui::EndDisabled();
          pop_field_style();

          if constexpr (N > 2) {
            ImGui::SameLine(0.f, kFieldGap);

            push_field_style(&colors::inspector::kVecFieldZ);
            ImGui::BeginDisabled();
            float z = value.z;
            ImGui::DragFloat(std::format("##{}:z", label).c_str(), &z, 0.f, 0.f, 0.f, "%.2f");
            draw_axis_accent(colors::inspector::kVecFieldZ);
            ImGui::EndDisabled();
            pop_field_style();
          }

          if constexpr (N > 3) {
            ImGui::SameLine(0.f, kFieldGap);

            push_field_style(&colors::inspector::kVecFieldW);
            ImGui::BeginDisabled();
            float w = value.w;
            ImGui::DragFloat(std::format("##{}:w", label).c_str(), &w, 0.f, 0.f, 0.f, "%.2f");
            draw_axis_accent(colors::inspector::kVecFieldW);
            ImGui::EndDisabled();
            pop_field_style();
          }

          ImGui::PopItemWidth();
          end_property_row();
        }

      }  // namespace detail

      bool property_mat4(const std::string_view label, glm::mat4& value, float speed) {
        glm::vec4 row0 = value[0];
        glm::vec4 row1 = value[1];
        glm::vec4 row2 = value[2];
        glm::vec4 row3 = value[3];
        bool changed = false;
        changed |= detail::property_vecn<4>("X0", row0, speed);
        changed |= detail::property_vecn<4>("X1", row1, speed);
        changed |= detail::property_vecn<4>("X2", row2, speed);
        changed |= detail::property_vecn<4>("X3", row3, speed);
        if (changed) {
          value[0] = row0;
          value[1] = row1;
          value[2] = row2;
          value[3] = row3;
        }
        return changed;
      }

      void property_mat4_readonly(const std::string_view label, const glm::mat4& value) {
        glm::vec4 row0 = value[0];
        glm::vec4 row1 = value[1];
        glm::vec4 row2 = value[2];
        glm::vec4 row3 = value[3];
        detail::property_vecn_readonly<4>("X0", row0, 0.f);
        detail::property_vecn_readonly<4>("X1", row1, 0.f);
        detail::property_vecn_readonly<4>("X2", row2, 0.f);
        detail::property_vecn_readonly<4>("X3", row3, 0.f);
      }

      bool property_mat3(const std::string_view label, glm::mat3& value, float speed) {
        glm::vec3 row0 = value[0];
        glm::vec3 row1 = value[1];
        glm::vec3 row2 = value[2];
        bool changed = false;
        changed |= detail::property_vecn<3>("X0", row0, speed);
        changed |= detail::property_vecn<3>("X1", row1, speed);
        changed |= detail::property_vecn<3>("X2", row2, speed);
        if (changed) {
          value[0] = row0;
          value[1] = row1;
          value[2] = row2;
        }
        return changed;
      }

      void property_mat3_readonly(const std::string_view label, const glm::mat3& value) {
        glm::vec3 row0 = value[0];
        glm::vec3 row1 = value[1];
        glm::vec3 row2 = value[2];
        detail::property_vecn_readonly<3>("X0", row0, 0.f);
        detail::property_vecn_readonly<3>("X1", row1, 0.f);
        detail::property_vecn_readonly<3>("X2", row2, 0.f);
      }

      bool property_color(const std::string_view label, glm::vec3& value) {
        begin_property_row(label);
        const std::string id = std::format("##{}", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool changed = ImGui::ColorEdit3(id.c_str(), &value.x, ImGuiColorEditFlags_Float);
        end_property_row();
        return changed;
      }

      bool property_color(const std::string_view label, glm::vec4& value) {
        begin_property_row(label);
        const std::string id = std::format("##{}", label);
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool changed = ImGui::ColorEdit4(id.c_str(), &value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf);
        end_property_row();
        return changed;
      }

      bool property_vec4(const std::string_view label, glm::vec4& value, float speed) {
        return detail::property_vecn<4>(label, value, speed);
      }

      void property_vec4_readonly(const std::string_view label, const glm::vec4& value) {
        detail::property_vecn_readonly<4>(label, value, 0.1f);
      }

      bool property_vec3(const std::string_view label, glm::vec3& value, float speed) {
        return detail::property_vecn<3>(label, value, speed);
      }

      void property_vec3_readonly(const std::string_view label, const glm::vec3& value) {
        detail::property_vecn_readonly<3>(label, value, 0.1f);
      }

      bool property_vec2(const std::string_view label, glm::vec2& value, float speed) {
        return detail::property_vecn<2>(label, value, speed);
      }

      void property_vec2_readonly(const std::string_view label, const glm::vec2& value) {
        detail::property_vecn_readonly<2>(label, value, 0.1f);
      }

      bool property_float(const std::string_view label, float& value, float speed) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_float_field(id.c_str(), value, speed);
        end_property_row();
        return changed;
      }

      bool property_int8(const std::string_view label, int8_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_int8_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_uint8(const std::string_view label, uint8_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_uint8_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_int16(const std::string_view label, int16_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_int16_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_uint16(const std::string_view label, uint16_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_uint16_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_int32(const std::string_view label, int32_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_int32_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_uint32(const std::string_view label, uint32_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_uint32_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_int64(const std::string_view label, int64_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_int64_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_uint64(const std::string_view label, uint64_t& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = drag_uint64_field(id.c_str(), value, nullptr);
        end_property_row();
        return changed;
      }

      bool property_bool(const std::string_view label, bool& value) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = inspector_checkbox(id.c_str(), value);
        end_property_row();
        return changed;
      }

      bool property_choice(const std::string_view label, int32_t& chosen, std::span<const std::string_view> names) {
        begin_property_row(label);
        const std::string id = std::format("##{}", label);
        const bool known = chosen >= 0 && static_cast<size_t>(chosen) < names.size();
        const std::string shown = known ? std::string{ names[static_cast<size_t>(chosen)] } : std::string{};
        bool changed = false;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo(id.c_str(), shown.c_str())) {
          for (size_t i = 0; i < names.size(); ++i) {
            const std::string name{ names[i] };
            const bool is_chosen = static_cast<int32_t>(i) == chosen;
            if (ImGui::Selectable(name.c_str(), is_chosen) && !is_chosen) {
              chosen = static_cast<int32_t>(i);
              changed = true;
            }
          }
          ImGui::EndCombo();
        }
        end_property_row();
        return changed;
      }

      void set_next_component_section_open(bool open) {
        s_next_section_open = open;
      }

      void list_heading(const std::string_view label, size_t count) {
        ImGui::TextDisabled("%.*s (%zu)", static_cast<int>(label.size()), label.data(), count);
      }

      list_item_scope::list_item_scope(size_t index) {
        ImGui::PushID(static_cast<int>(index));
      }

      list_item_scope::~list_item_scope() {
        ImGui::PopID();
      }

      bool list_remove_button() {
        return ImGui::SmallButton("Remove");
      }

      bool list_add_button(const std::string_view label) {
        const std::string text = std::format("Add###add:{}", label);
        return ImGui::SmallButton(text.c_str());
      }

      bool property_text(const std::string_view label, char* buf, uint32_t buf_size) {
        begin_property_row(label);
        std::string id = std::format("##{}", label);
        bool changed = input_text_field(id.c_str(), buf, buf_size);
        end_property_row();
        return changed;
      }

      void property_display(const std::string_view label, const std::string_view value_text, const glm::vec4& text_color) {
        begin_property_row(label);
        /// if a custom color is provided (non-zero alpha), use it
        if (text_color.a > 0.f) {
          ImGui::PushStyleColor(ImGuiCol_Text, colors::rgba_to_imvec4(text_color));
        }
        std::string id = std::format("##{}", label);
        display_text_field(id.c_str(), value_text);
        if (text_color.a > 0.f) {
          ImGui::PopStyleColor();
        }
        end_property_row();
      }

      namespace detail {

        glm::vec4 get_asset_slot_border_color(asset_slot_state state) {
          switch (state) {
            case asset_slot_state::EMPTY: return colors::scene_object::kAssetSlotEmpty;
            case asset_slot_state::DRAG_HOVER: return colors::scene_object::kAssetSlotDragHover;
            case asset_slot_state::FILLED: return colors::scene_object::kAssetSlotFilled;
            case asset_slot_state::LOADING: return colors::scene_object::kAssetSlotLoading;
            case asset_slot_state::INVALID:
            default:
              return colors::scene_object::kAssetSlotInvalid;
          }
        }

      }  // namespace detail

      void draw_asset_slot(const std::string_view label, const std::string_view asset_name, asset_slot_state state) {
        ImDrawList* dl = ImGui::GetWindowDrawList();

        begin_property_row(label);

        const glm::vec4 border_color = detail::get_asset_slot_border_color(state);

        push_field_style();

        std::string display = asset_name.empty() ? std::string("None") : std::string(asset_name);
        std::string id = std::format("##{}_asset", label);

        char buf[256];
        std::strncpy(buf, display.c_str(), sizeof(buf));
        buf[sizeof(buf) - 1] = '\0';
        ImGui::BeginDisabled();
        ImGui::InputText(id.c_str(), buf, sizeof(buf), ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();

        ImVec2 item_min = ImGui::GetItemRectMin();
        ImVec2 item_max = ImGui::GetItemRectMax();
        dl->AddRect(item_min, item_max, colors::to_im_col(border_color), 3.f, 0, 2.f);

        pop_field_style();

        end_property_row();
      }

      opt<natural_t> property_asset_slot(const std::string_view label, natural_t asset_id, const std::string_view current_asset_name, const asset::type field_asset_type, asset_handler* handler) {
        opt<natural_t> out_dropped_id = {};
        ImDrawList* dl = ImGui::GetWindowDrawList();

        asset_slot_state state = (asset_id != 0) ?
          asset_slot_state::FILLED :
          asset_slot_state::EMPTY;
        if (handler != nullptr && state == asset_slot_state::FILLED) {
          state = handler->asset_exists(asset_id) ?
            asset_slot_state::FILLED :
            asset_slot_state::INVALID;
        }
        if (handler != nullptr && state == asset_slot_state::FILLED) {
          state = handler->asset_loaded(asset_id) ?
            asset_slot_state::FILLED :
            asset_slot_state::LOADING;
        }

        begin_property_row(label);
        push_field_style();

        std::string display = current_asset_name.empty() ? "" : std::string(current_asset_name);
        if (state == asset_slot_state::INVALID) {
          display = "Invalid Asset";
        }
        std::string id = std::format("##{}_asset_slot", label);

        char buf[256];
        std::strncpy(buf, display.c_str(), sizeof(buf));
        buf[sizeof(buf) - 1] = '\0';
        ImGui::BeginDisabled();
        ImGui::InputText(id.c_str(), buf, sizeof(buf), ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();

        if (ImGui::BeginDragDropTarget()) {
          // const ImGuiPayload* hovering_payload = ImGui::AcceptDragDropPayload(asset_browser_w::kDragDropPayloadType, ImGuiDragDropFlags_AcceptPeekOnly);
          // const ImGuiPayload* dropped_payload = ImGui::AcceptDragDropPayload(asset_browser_w::kDragDropPayloadType);

          // if (hovering_payload != nullptr) {
          //   OTHER_ASSERT(hovering_payload->Data != nullptr, "Expected asset drag-and-drop payload data");
          //   const auto* data = static_cast<const asset_browser_w::asset_drag_drop_payload*>(hovering_payload->Data);
          //   OTHER_ASSERT(data != nullptr, "Expected asset drag-and-drop payload data");

          //   if (data->asset_type == field_asset_type) {
          //     CORE_LOG_DEBUG("Accepting hovered asset id {} of type {}", data->handler_asset_id, data->asset_type);
          //     state = asset_slot_state::DRAG_HOVER;
          //   }
          // }

          // if (dropped_payload != nullptr) {
          //   OTHER_ASSERT(dropped_payload->Data != nullptr, "Expected asset drag-and-drop payload data");
          //   const auto* data = static_cast<const asset_browser_w::asset_drag_drop_payload*>(dropped_payload->Data);
          //   OTHER_ASSERT(data != nullptr, "Expected asset drag-and-drop payload data");

          //   if (data->asset_type == field_asset_type) {
          //     CORE_LOG_DEBUG("Dropped asset drag-and-drop payload detected: asset id {} of type {}", data->handler_asset_id, data->asset_type);
          //     out_dropped_id = data->handler_asset_id;
          //   }
          // }
          ImGui::EndDragDropTarget();
        }

        const glm::vec4 border_color = detail::get_asset_slot_border_color(state);

        ImVec2 item_min = ImGui::GetItemRectMin();
        ImVec2 item_max = ImGui::GetItemRectMax();
        dl->AddRect(item_min, item_max, colors::to_im_col(border_color), 3.f, 0, 2.f);

        pop_field_style();
        end_property_row();

        return out_dropped_id;
      }

      bool draw_add_component_button(const std::string_view label) {
        ImVec2 cursor = ImGui::GetCursorScreenPos();
        float avail_w = ImGui::GetContentRegionAvail().x;
        float h = ImGui::GetFrameHeight();
        uint32_t flags = 0;

        /// adapted from ImGui::ButtonEx() (imgui_widgets.cpp), with custom color/styling
        ///  swapped in mid-function
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) {
          return false;
        }

        ImGuiContext& g = *GImGui;
        const ImGuiStyle& style = g.Style;
        const ImGuiID id = window->GetID(label.data());
        const ImVec2 label_size = ImGui::CalcTextSize(label.data(), NULL, true);

        ImVec2 pos = window->DC.CursorPos;
        // Try to vertically align buttons that are smaller/have no padding so that text baseline matches (bit hacky, since it shouldn't be a flag)
        if ((flags & ImGuiButtonFlags_AlignTextBaseLine) && style.FramePadding.y < window->DC.CurrLineTextBaseOffset) {
          pos.y += window->DC.CurrLineTextBaseOffset - style.FramePadding.y;
        }
        ImVec2 size = ImGui::CalcItemSize(ImVec2{ avail_w, h }, label_size.x + style.FramePadding.x * 2.0f, label_size.y + style.FramePadding.y * 2.0f);

        const ImRect bb(pos, ImVec2{ pos.x + size.x, pos.y + size.y });
        ImGui::ItemSize(size, style.FramePadding.y);
        if (!ImGui::ItemAdd(bb, id)) {
          return false;
        }

        constexpr glm::vec4 kAddComponentButton = glm::vec4{ 0.2f, 0.2f, 0.2f, 1.f };
        constexpr glm::vec4 kAddComponentButtonHover = glm::vec4{ 0.3f, 0.3f, 0.3f, 1.f };
        constexpr glm::vec4 kAddComponentButtonActive = glm::vec4{ 0.4f, 0.4f, 0.4f, 1.f };

        bool hovered, held;
        bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held, flags);
        const bool held_and_hovered = held && hovered;
        ImU32 col = 0;
        if (held_and_hovered) {
          col = colors::to_im_col(kAddComponentButtonActive);
        } else if (hovered) {
          col = colors::to_im_col(kAddComponentButtonHover);
        } else {
          col = colors::to_im_col(kAddComponentButton);
        }
        ImGui::RenderNavCursor(bb, id);
        ImGui::RenderFrame(bb.Min, bb.Max, col, true, style.FrameRounding);

        // if (g.LogEnabled) {
        //   LogSetNextTextDecoration("[", "]");
        // }
        ImRect shift_bb = {
          bb.Min.x + style.FramePadding.x,
          bb.Min.y + style.FramePadding.y,
          bb.Max.x - style.FramePadding.x,
          bb.Max.y - style.FramePadding.y
        };
        ImGui::RenderTextClipped(shift_bb.Min, shift_bb.Max, label.data(), NULL, &label_size, style.ButtonTextAlign, &shift_bb);
        /// end of ImGui::ButtonEx() code

        return pressed;
      }

      void draw_no_selection_message() {
      }

      void draw_multi_selection_message(uint32_t count) {
      }

    }  // namespace inspector
  }  // namespace ui
}  // namespace other