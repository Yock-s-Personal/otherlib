/**
 * \file tests/ui/menu_tests.cpp
 *
 * a menu's items put in by a path and taken out again, and the menus the path made going
 * with the last thing in them
 **/
#include "ui/menu-bar/menu.hpp"

#include "other_test.hpp"

namespace other {
  namespace {

    ui::menu_item item_of(const std::string_view name, natural_t id) {
      return ui::menu_item{ .name = std::string{ name }, .id = id };
    }

  }  // namespace

  class menu_tests : public other_test {};

  TEST_F(menu_tests, a_path_makes_the_menus_it_names_once) {
    ui::menu file = { .name = "File" };
    ui::menu& recent = ui::menu_at(file, "Project/Recent");
    recent.items.push_back(item_of("Game", 1));
    EXPECT_EQ(recent.name, "Recent");
    EXPECT_TRUE(recent.added);

    ASSERT_EQ(file.sub_menus.size(), 1u);
    EXPECT_EQ(file.sub_menus[0].name, "Project");
    EXPECT_TRUE(file.sub_menus[0].added);

    /// named again, they are the ones that are there
    ui::menu_at(file, "Project/Recent").items.push_back(item_of("Other Game", 2));
    ui::menu_at(file, "Project").items.push_back(item_of("New", 3));
    ASSERT_EQ(file.sub_menus.size(), 1u);
    ASSERT_EQ(file.sub_menus[0].sub_menus.size(), 1u);
    EXPECT_EQ(file.sub_menus[0].sub_menus[0].items.size(), 2u);
    EXPECT_EQ(file.sub_menus[0].items.size(), 1u);

    /// no path is the menu itself, and a path written loosely is the same path
    EXPECT_EQ(&ui::menu_at(file, ""), &file);
    EXPECT_EQ(&ui::menu_at(file, "/Project//Recent/"), &ui::menu_at(file, "Project/Recent"));
    EXPECT_FALSE(file.added);
  }

  TEST_F(menu_tests, a_menu_the_path_made_goes_with_the_last_thing_in_it) {
    ui::menu file = { .name = "File" };
    ui::menu_at(file, "Project/Recent").items.push_back(item_of("Game", 1));
    ui::menu_at(file, "Project/Recent").items.push_back(item_of("Other Game", 2));
    ui::menu_at(file, "Project").items.push_back(item_of("New", 3));

    EXPECT_TRUE(ui::take_menu_item(file, 1));
    ASSERT_EQ(file.sub_menus[0].sub_menus.size(), 1u) << "it still has an item";
    EXPECT_TRUE(ui::take_menu_item(file, 2));
    ASSERT_EQ(file.sub_menus.size(), 1u) << "Project still has an item of its own";
    EXPECT_TRUE(file.sub_menus[0].sub_menus.empty());

    EXPECT_TRUE(ui::take_menu_item(file, 3));
    EXPECT_TRUE(file.sub_menus.empty());
    EXPECT_TRUE(ui::menu_is_empty(file));
  }

  TEST_F(menu_tests, emptying_a_whole_path_takes_every_menu_of_it) {
    ui::menu tools = { .name = "Tools" };
    ui::menu_at(tools, "Build/Platforms/Desktop").items.push_back(item_of("Windows", 7));
    EXPECT_TRUE(ui::take_menu_item(tools, 7));
    EXPECT_TRUE(tools.sub_menus.empty());
  }

  TEST_F(menu_tests, a_menu_that_was_there_stays_when_it_is_emptied) {
    ui::menu file = { .name = "File", .sub_menus = { ui::menu{ .name = "Project" } } };
    ui::menu_at(file, "Project").items.push_back(item_of("Compile", 4));
    EXPECT_FALSE(file.sub_menus[0].added);

    EXPECT_TRUE(ui::take_menu_item(file, 4));
    ASSERT_EQ(file.sub_menus.size(), 1u);
    EXPECT_TRUE(file.sub_menus[0].items.empty());
  }

  TEST_F(menu_tests, a_menu_filled_in_as_it_is_drawn_is_not_empty) {
    ui::menu view = { .name = "View" };
    EXPECT_TRUE(ui::menu_is_empty(view));
    view.dynamic_sub_menus = []() {
    };
    EXPECT_FALSE(ui::menu_is_empty(view));

    ui::menu windows = { .name = "Windows", .added = true };
    windows.dynamic_items = []() {
    };
    ui::menu top = { .name = "Top", .sub_menus = { windows } };
    top.sub_menus[0].items.push_back(item_of("One", 5));
    EXPECT_TRUE(ui::take_menu_item(top, 5));
    EXPECT_EQ(top.sub_menus.size(), 1u);
  }

  TEST_F(menu_tests, an_item_is_found_and_taken_by_its_number_only) {
    ui::menu file = { .name = "File" };
    file.items.push_back(item_of("Exit", 0));
    ui::menu_at(file, "Project").items.push_back(item_of("New", 9));

    ASSERT_NE(ui::find_menu_item(file, 9), nullptr);
    EXPECT_EQ(ui::find_menu_item(file, 9)->name, "New");
    EXPECT_EQ(ui::find_menu_item(file, 8), nullptr);
    /// 0 is an item that was not added to be taken out
    EXPECT_EQ(ui::find_menu_item(file, 0), nullptr);
    EXPECT_FALSE(ui::take_menu_item(file, 0));
    EXPECT_FALSE(ui::take_menu_item(file, 8));
    EXPECT_EQ(file.items.size(), 1u);
  }

  TEST_F(menu_tests, a_menu_is_written_a_line_a_menu_and_a_line_an_item) {
    ui::menu file = { .name = "File" };
    ui::menu_at(file, "Project").items.push_back(item_of("New", 1));
    file.items.push_back(item_of("Save", 2));
    file.items.back().shortcut = "Ctrl+S";
    file.items.push_back(item_of("Exit", 3));
    file.items.back().enabled = false;
    ui::menu view = { .name = "View" };
    view.dynamic_sub_menus = []() {
    };

    EXPECT_EQ(ui::menu_text(file),
              "File:\n"
              "  Project:\n"
              "    - New\n"
              "  - Save  (Ctrl+S)\n"
              "  - Exit  (greyed)\n");
    EXPECT_EQ(ui::menu_text(view, 1),
              "  View:\n"
              "    (filled in as it is drawn)\n");
  }

}  // namespace other
