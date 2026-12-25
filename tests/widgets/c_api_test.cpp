// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <gtest/gtest.h>

#include <lui/widgets/widgets.h>

#include <string>

#include <lui/widgets/widget.hpp>

// The C functions, used without a window, so no main object is needed

namespace {
void count (void* data) { ++*static_cast<int*> (data); }

using lui::widgets::KeyEvent;
using lui::widgets::TextEvent;
using lui::widgets::Widget;

// Calls a widget's keyboard methods as the toolkit does when a window gets
// keys. They're protected, so they're reached through a class that extends
// Widget.
struct Keyboard : Widget {
    static bool press (LuiWidget* w, int key, uint32_t mods) {
        return (as_widget (w)->*(&Keyboard::key_down)) (KeyEvent (key, mods));
    }
    static bool lift (LuiWidget* w, int key, uint32_t mods) {
        return (as_widget (w)->*(&Keyboard::key_up)) (KeyEvent (key, mods));
    }
    static bool text (LuiWidget* w, const char* text, uint32_t mods) {
        return (as_widget (w)->*(&Keyboard::text_entry)) (TextEvent (text, mods));
    }
    static void focus (LuiWidget* w, bool focused) {
        (as_widget (w)->*(&Keyboard::focus_changed)) (focused);
    }
    static Widget* as_widget (LuiWidget* w) { return reinterpret_cast<Widget*> (w); }
};

// What a widget's keyboard callbacks were given
struct Typed {
    std::string log;
};

bool typed_key (void* data, uint32_t key, uint32_t mods) {
    static_cast<Typed*> (data)->log += "key " + std::to_string (key) + " " + std::to_string (mods) + "\n";
    return key == LUI_KEY_LEFT;
}

bool typed_text (void* data, const char* text, uint32_t mods) {
    static_cast<Typed*> (data)->log += "text " + std::string (text) + " " + std::to_string (mods) + "\n";
    return true;
}

void typed_focus (void* data, bool focused) {
    static_cast<Typed*> (data)->log += focused ? "focus in\n" : "focus out\n";
}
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

TEST (WidgetsC, KeysTextAndFocusReachTheCallbacks) {
    Typed typed;
    LuiWidget* w = lui_widget_new();

    // Without callbacks, the widget uses nothing
    EXPECT_FALSE (Keyboard::press (w, 'a', 0));
    EXPECT_FALSE (Keyboard::text (w, "a", 0));

    lui_widget_on_key_down (w, typed_key, &typed);
    lui_widget_on_key_up (w, typed_key, &typed);
    lui_widget_on_text (w, typed_text, &typed);
    lui_widget_on_focus (w, typed_focus, &typed);

    // Each callback gets the key or text and the modifiers, and says whether
    // it used them
    EXPECT_TRUE (Keyboard::press (w, LUI_KEY_LEFT, 1));
    EXPECT_FALSE (Keyboard::lift (w, 'a', 0));
    EXPECT_TRUE (Keyboard::text (w, "\xc3\xa9", 1));
    Keyboard::focus (w, true);
    Keyboard::focus (w, false);
    EXPECT_EQ (typed.log, "key 57397 1\nkey 97 0\ntext \xc3\xa9 1\nfocus in\nfocus out\n");

    // Outside a window, there's no focus to take
    lui_widget_grab_focus (w);
    EXPECT_FALSE (lui_widget_focused (w));
    lui_widget_release_focus (w);
    lui_widget_set_background (w, 0xff123456); // or a window to give a color to
    lui_widget_free (w);
}

TEST (WidgetsC, AnUnknownBackendGivesNull) {
    EXPECT_EQ (lui_main_new ("no such backend"), nullptr);
}
