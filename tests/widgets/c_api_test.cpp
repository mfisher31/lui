// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <gtest/gtest.h>

#include <lui/widgets/widgets.h>

// The C functions, used without a window, so no main object is needed

namespace {
void count (void* data) { ++*static_cast<int*> (data); }
} // namespace

TEST (WidgetsC, ResizingCallsResized) {
    int resized   = 0;
    LuiWidget* w  = lui_widget_new();
    lui_widget_on_resized (w, count, &resized);
    lui_widget_set_size (w, 320, 200);
    EXPECT_EQ (resized, 1);
    EXPECT_EQ (lui_widget_width (w), 320);
    EXPECT_EQ (lui_widget_height (w), 200);
    lui_widget_set_bounds (w, 10, 20, 320, 200);
    EXPECT_EQ (lui_widget_x (w), 10);
    EXPECT_EQ (lui_widget_y (w), 20);
    lui_widget_on_resized (w, nullptr, nullptr);
    lui_widget_set_size (w, 100, 100);
    EXPECT_EQ (resized, 1);
    lui_widget_free (w);
}

TEST (WidgetsC, WidgetsStartHidden) {
    LuiWidget* parent = lui_widget_new();
    LuiWidget* child  = lui_widget_new();
    lui_widget_add (parent, child);
    EXPECT_FALSE (lui_widget_visible (child));
    // Showing all of a widget shows its children, not the widget itself
    lui_widget_show_all (parent);
    EXPECT_FALSE (lui_widget_visible (parent));
    EXPECT_TRUE (lui_widget_visible (child));
    lui_widget_free (child);
    lui_widget_free (parent);
}

// The toolkit's own answer, which a handler can fall back on: a widget
// takes the mouse only where a child it shows takes it
TEST (WidgetsC, TheBaseObstructedIsWhereAChildIs) {
    LuiWidget* parent = lui_widget_new();
    LuiWidget* child  = lui_widget_new();
    lui_widget_set_size (parent, 100, 100);
    lui_widget_add (parent, child);
    lui_widget_set_bounds (child, 10, 10, 20, 20);
    lui_widget_on_obstructed (parent, [] (void*, int32_t, int32_t) { return false; }, nullptr);
    lui_widget_on_obstructed (child, [] (void*, int32_t, int32_t) { return true; }, nullptr);
    EXPECT_FALSE (lui_widget_base_obstructed (parent, 15, 15)); // the child is hidden
    lui_widget_show_all (parent);
    EXPECT_TRUE (lui_widget_base_obstructed (parent, 15, 15));
    EXPECT_FALSE (lui_widget_base_obstructed (parent, 50, 50));
    lui_widget_free (child);
    lui_widget_free (parent);
}

TEST (WidgetsC, AWidgetCanBeFreedBeforeOrAfterItsParent) {
    // A child freed first leaves its parent
    LuiWidget* parent = lui_widget_new();
    LuiWidget* child  = lui_widget_new();
    lui_widget_add (parent, child);
    lui_widget_free (child);
    lui_widget_free (parent);

    // A parent freed first leaves its child without one
    parent = lui_widget_new();
    child  = lui_widget_new();
    lui_widget_add (parent, child);
    lui_widget_free (parent);
    lui_widget_free (child);
}

TEST (WidgetsC, RangedWidgetsHoldAValue) {
    int changed     = 0;
    LuiWidget* dial = lui_dial_new();
    lui_ranged_on_value_changed (dial, count, &changed);
    lui_ranged_set_range (dial, 0, 10);
    lui_ranged_set_value (dial, 4);
    EXPECT_DOUBLE_EQ (lui_ranged_value (dial), 4);
    EXPECT_EQ (changed, 0);
    // A function for another kind of widget does nothing
    lui_button_set_text (dial, "no");
    lui_widget_free (dial);
}

TEST (WidgetsC, AnUnknownBackendGivesNull) {
    EXPECT_EQ (lui_main_new ("no such backend"), nullptr);
}
