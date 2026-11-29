/**
 * \file ui/menu-bar/menu.cpp
 **/
#include "ui/menu-bar/menu.hpp"

#include <algorithm>
#include <format>

#include <imgui/imgui.h>

namespace other {
  namespace ui {

    void menu::render() {
      if (ImGui::BeginMenu(name.c_str())) {
        if (dynamic_sub_menus != nullptr) {
          dynamic_sub_menus();
        }

        for (auto& sub_menu : sub_menus) {
          sub_menu.render();
        }

        if (dynamic_items != nullptr) {
          dynamic_items();
        }

        for (auto& item : items) {
          item.render();
        }

        ImGui::EndMenu();
      }
    }

    menu& menu_at(menu& top, const std::string_view path) {
      menu* target = &top;
      std::string_view rest = path;
      while (!rest.empty()) {
        const size_t next = rest.find('/');
        const std::string_view part = rest.substr(0, next);
        rest = next == std::string_view::npos ? std::string_view{} : rest.substr(next + 1);
        if (part.empty()) {
          continue;
        }

        auto sub_menu = std::ranges::find(target->sub_menus, part, &menu::name);
        if (sub_menu == target->sub_menus.end()) {
          target->sub_menus.push_back(menu{ .name = std::string{ part }, .added = true });
          sub_menu = std::prev(target->sub_menus.end());
        }
        target = &*sub_menu;
      }
      return *target;
    }

    menu_item* find_menu_item(menu& in, natural_t id) {
      if (id == 0) {
        return nullptr;
      }
      const auto found = std::ranges::find(in.items, id, &menu_item::id);
      if (found != in.items.end()) {
        return &*found;
      }
      for (menu& sub_menu : in.sub_menus) {
        if (menu_item* item = find_menu_item(sub_menu, id); item != nullptr) {
          return item;
        }
      }
      return nullptr;
    }

    bool take_menu_item(menu& from, natural_t id) {
      if (id == 0) {
        return false;
      }
      const auto found = std::ranges::find(from.items, id, &menu_item::id);
      if (found != from.items.end()) {
        from.items.erase(found);
        return true;
      }

      for (auto sub_menu = from.sub_menus.begin(); sub_menu != from.sub_menus.end(); ++sub_menu) {
        if (!take_menu_item(*sub_menu, id)) {
          continue;
        }
        if (sub_menu->added && menu_is_empty(*sub_menu)) {
          from.sub_menus.erase(sub_menu);
        }
        return true;
      }
      return false;
    }

    bool menu_is_empty(const menu& of) {
      return of.items.empty() && of.sub_menus.empty() && of.dynamic_sub_menus == nullptr && of.dynamic_items == nullptr;
    }

    std::string menu_text(const menu& of, size_t depth) {
      const std::string indent(depth * 2, ' ');
      std::string text = std::format("{}{}:\n", indent, of.name);
      if (of.dynamic_sub_menus != nullptr || of.dynamic_items != nullptr) {
        text += std::format("{}  (filled in as it is drawn)\n", indent);
      }
      for (const menu& sub_menu : of.sub_menus) {
        text += menu_text(sub_menu, depth + 1);
      }
      for (const menu_item& item : of.items) {
        text += std::format("{}  - {}{}{}\n", indent, item.name, item.shortcut.empty() ? "" : std::format("  ({})", item.shortcut), item.enabled ? "" : "  (greyed)");
      }
      return text;
    }

  }  // namespace ui
}  // namespace other