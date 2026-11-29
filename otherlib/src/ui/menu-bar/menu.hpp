/**
 * \file ui/menu-bar/menu.hpp
 **/
#ifndef OTHERLIB_UI_MENU_BAR_MENU_HPP
#define OTHERLIB_UI_MENU_BAR_MENU_HPP

#include <string>
#include <string_view>

#include "ui/menu-bar/menu_item.hpp"

namespace other {
  namespace ui {

    struct menu {
      std::string name;
      ostd::vector<menu> sub_menus;
      ostd::vector<menu_item> items;

      std::function<void()> dynamic_sub_menus = nullptr;
      std::function<void()> dynamic_items = nullptr;

      /// made by adding an item under its name: it goes when the last thing in it does
      bool added = false;

      void render();
    };

    /// the menu a path names inside this one, "Project/Recent", made as it is first named.
    ///  an empty path is the menu itself
    menu& menu_at(menu& top, const std::string_view path);
    menu_item* find_menu_item(menu& in, natural_t id);
    /// takes the item out, and with it each menu inside this one that adding items made
    ///  and that now has nothing in it. false when the item is not in this menu
    bool take_menu_item(menu& from, natural_t id);
    /// nothing in it, and nothing that fills it as it is drawn
    bool menu_is_empty(const menu& of);
    /// a line for the menu and a line for each thing in it, two spaces further in
    std::string menu_text(const menu& of, size_t depth = 0);

  }  // namespace ui
}  // namespace other

#endif  // OTHERLIB_UI_MENU_BAR_MENU_HPP