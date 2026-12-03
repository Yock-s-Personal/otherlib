/**
 * \file ui/inspector_widgets.hpp
 **/
#ifndef OTHERLIB_UI_INSPECTOR_WIDGETS_HPP
#define OTHERLIB_UI_INSPECTOR_WIDGETS_HPP

#include <array>
#include <span>
#include <string_view>
#include <type_traits>

#include <glm/glm.hpp>
#include <imgui/imgui.h>
#include <magic_enum/magic_enum.hpp>

#include "core/defines.hpp"

#include "asset/asset.hpp"

namespace other {

  struct scene_object;
  class asset_handler;

  namespace ui {
    namespace inspector {

      constexpr float kObjectHeaderHeight = 36.f;
      constexpr float kComponentHeaderHeight = 28.f;
      constexpr float kPropertyRowHeight = 24.f;
      constexpr float kPropertyLabelWidth = 200.f;
      constexpr float kPropertyLabelMinWidth = 110.f;
      constexpr float kFieldMaxWidth = 200.f;
      constexpr float kComponentDotRadius = 3.f;
      constexpr float kIconSize = 22.f;
      constexpr float kInnerPadding = 14.f;
      constexpr float kFieldHeight = 22.f;
      constexpr float kFieldGap = 3.f;
      constexpr float kAddComponentButtonHeight = 28.f;

      struct component_section_flags {
        bool modified = false;
        bool removable = true;
        bool disabled = false;
      };

      /// returns the glm::vec4 signature color for the given component type
      // glm::vec4 get_component_color(component::id tag);

      void draw_object_header(const std::string_view object_name, natural_t object_id, const glm::vec4& icon_color);
      bool draw_object_header_editable(char* name_buf, uint32_t buf_size, natural_t object_id, const glm::vec4& icon_color);

      bool begin_component_section(const std::string_view component_name, const glm::vec4& color, component_section_flags flags = {}, bool* out_remove_requested = nullptr);
      void end_component_section();

      void begin_property_row(const std::string_view label, float label_width = kPropertyLabelWidth);
      /// the colour the rows drawn next write their labels in, in the place of the usual
      ///  one: for whoever marks rows, as a field that is not as its prefab has it is
      ///  marked. null puts the usual one back
      void set_property_label_color(const glm::vec4* color);
      /// a colour as a swatch that opens a picker, with its numbers beside it
      bool property_color(const std::string_view label, glm::vec3& value);
      bool property_color(const std::string_view label, glm::vec4& value);
      void end_property_row();

      bool drag_float_field(const char* id, float& value, float speed = 0.1f, const glm::vec4* axis_color = nullptr);
      bool drag_int8_field(const char* id, int8_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_uint8_field(const char* id, uint8_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_int16_field(const char* id, int16_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_uint16_field(const char* id, uint16_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_int32_field(const char* id, int32_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_uint32_field(const char* id, uint32_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_int64_field(const char* id, int64_t& value, const glm::vec4* axis_color = nullptr);
      bool drag_uint64_field(const char* id, uint64_t& value, const glm::vec4* axis_color = nullptr);
      bool input_text_field(const char* id, char* buf, uint32_t buf_size);
      void display_text_field(const char* id, const std::string_view text);
      bool inspector_checkbox(const char* id, bool& value);
      bool property_mat4(const std::string_view label, glm::mat4& value, float speed);
      void property_mat4_readonly(const std::string_view label, const glm::mat4& value);
      bool property_mat3(const std::string_view label, glm::mat3& value, float speed);
      void property_mat3_readonly(const std::string_view label, const glm::mat3& value);
      bool property_vec4(const std::string_view label, glm::vec4& value, float speed);
      void property_vec4_readonly(const std::string_view label, const glm::vec4& value);
      bool property_vec3(const std::string_view label, glm::vec3& value, float speed = 0.1f);
      void property_vec3_readonly(const std::string_view label, const glm::vec3& value);
      bool property_vec2(const std::string_view label, glm::vec2& value, float speed = 0.1f);
      void property_vec2_readonly(const std::string_view label, const glm::vec2& value);
      bool property_float(const std::string_view label, float& value, float speed = 0.1f);
      bool property_int8(const std::string_view label, int8_t& value);
      bool property_uint8(const std::string_view label, uint8_t& value);
      bool property_int16(const std::string_view label, int16_t& value);
      bool property_uint16(const std::string_view label, uint16_t& value);
      bool property_int32(const std::string_view label, int32_t& value);
      bool property_uint32(const std::string_view label, uint32_t& value);
      bool property_int64(const std::string_view label, int64_t& value);
      bool property_uint64(const std::string_view label, uint64_t& value);
      bool property_bool(const std::string_view label, bool& value);
      /// one of a list of names, by its place in the list. a place outside it shows as
      ///  nothing chosen
      bool property_choice(const std::string_view label, int32_t& chosen, std::span<const std::string_view> names);

      /// the next component section is drawn open, or shut, whatever it was: for a
      ///  section that is of no use on the object that is shown
      void set_next_component_section_open(bool open);

      /// a list's name and how many it holds, over its things
      void list_heading(const std::string_view label, size_t count);
      /// one thing of a list: its rows are its own while this lives, whatever their names
      class list_item_scope {
       public:
        explicit list_item_scope(size_t index);
        ~list_item_scope();
        list_item_scope(const list_item_scope&) = delete;
        list_item_scope& operator=(const list_item_scope&) = delete;
      };
      /// under a thing's rows: true when it is to be taken out
      bool list_remove_button();
      /// under a list's things: true when one is to be added
      bool list_add_button(const std::string_view label);

      /// any enum, as a list of its values by the names the code gives them. a value
      ///  whose name begins NUM_ is a count of the others and is not offered
      template <typename E>
        requires std::is_enum_v<E>
      bool property_enum(const std::string_view label, E& value) {
        constexpr auto kEntries = magic_enum::enum_entries<E>();
        std::array<std::string_view, kEntries.size()> names = {};
        std::array<E, kEntries.size()> values = {};
        size_t count = 0;
        int32_t chosen = -1;
        for (const auto& [entry, name] : kEntries) {
          if (name.starts_with("NUM_")) {
            continue;
          }
          if (entry == value) {
            chosen = static_cast<int32_t>(count);
          }
          names[count] = name;
          values[count] = entry;
          ++count;
        }

        if (!property_choice(label, chosen, std::span{ names.data(), count }) || chosen < 0 || static_cast<size_t>(chosen) >= count) {
          return false;
        }
        value = values[static_cast<size_t>(chosen)];
        return true;
      }
      bool property_text(const std::string_view label, char* buf, uint32_t buf_size);
      void property_display(const std::string_view label, const std::string_view value_text, const glm::vec4& text_color = glm::vec4(0));

      //  asset reference field with colored border based on state.
      enum class asset_slot_state : uint32_t {
        EMPTY = 0,
        DRAG_HOVER,
        LOADING,
        FILLED,
        INVALID,
      };

      void draw_asset_slot(const std::string_view label, const std::string_view asset_name, asset_slot_state state);

      /// returns id if an asset is dropped into the slot, or nullopt if no drop occurred
      opt<natural_t> property_asset_slot(const std::string_view label, natural_t asset_id, const std::string_view current_asset_name, const asset::type field_asset_type, asset_handler* handler = nullptr);

      bool draw_add_component_button(const std::string_view label);

      void draw_no_selection_message();
      void draw_multi_selection_message(uint32_t count);

      static inline void draw_filled_circle(ImDrawList* dl, const ImVec2& center, float radius, ImU32 color) {
        dl->AddCircleFilled(center, radius, color);
      }

    }  // namespace inspector
  }  // namespace ui
}  // namespace other

#endif  // OTHERLIB_UI_INSPECTOR_WIDGETS_HPP