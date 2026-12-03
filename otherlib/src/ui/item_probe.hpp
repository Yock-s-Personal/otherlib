/**
 * \file ui/item_probe.hpp
 * where widgets were drawn on the screen, by their labels, kept for the frame after: for a
 * tool that points at them from outside, as a test that uses the pointer does. nothing is
 * kept unless it is turned on
 **/
#ifndef OTHERLIB_UI_ITEM_PROBE_HPP
#define OTHERLIB_UI_ITEM_PROBE_HPP

#include <string_view>

#include "core/defines.hpp"

namespace other {
  namespace ui {

    void note_items(bool on);
    /// for one who would make a label only to have it noted
    bool noting_items();
    /// the item that was just drawn, under that label. does nothing while noting is off
    void note_item(const std::string_view label);
    /// the rectangle, four floats, of an item drawn last frame under that label: the first
    ///  of them for 0, the next for 1. false when there was none
    bool noted_item(const std::string_view label, int32_t which, float* out_rectangle);

  }  // namespace ui
}  // namespace other

#endif  // OTHERLIB_UI_ITEM_PROBE_HPP
