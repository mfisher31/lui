/* SPDX-FileCopyrightText: 2026 Michael Fisher
   SPDX-License-Identifier: ISC */

/** @file widgets.h
    lui-widgets-c: lui-widgets as C functions, for code that can call C but
    not C++, such as Lui's own `widgets` module.

    A widget is a LuiWidget, made by lui_widget_new. It draws and handles
    input by calling the callbacks set on it.

    A callback is set with the function it calls and user data, which the
    function is given first, before its own arguments. Setting a callback
    again replaces it, and a NULL function removes it. */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <lui/graphics/graphics.h>

#if defined(_WIN32)
#    if defined(LUI_WIDGETS_C_BUILDING)
#        define LUI_WIDGETS_C_API __declspec(dllexport)
#    else
#        define LUI_WIDGETS_C_API __declspec(dllimport)
#    endif
#else
#    define LUI_WIDGETS_C_API __attribute__ ((visibility ("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LuiMain LuiMain;
typedef struct LuiWidget LuiWidget;

/** A mouse event, in the coordinates of the widget it's given to. */
typedef struct LuiEvent {
    double x;
    double y;
    int32_t clicks; /**< how many clicks in a row: 2 for a double click */
    uint32_t mods;  /**< the modifier keys held: shift 1, control 2, alt 4, super 8 */
} LuiEvent;

/* The event loop. It's kept apart from the widgets, so it can move to a
   module of its own without the widget functions changing. */

/** A main object, which runs the event loop and makes windows, drawing
    with `backend`: "default" for the platform's own, or "core_graphics",
    "direct2d", "gdi", "cairo" or "opengl". NULL if that backend isn't
    built. */
LUI_WIDGETS_C_API LuiMain* lui_main_new (const char* backend);

/** Frees a main object. Its windows close when the widgets shown in them
    are freed, and it's freed once they all have been. */
LUI_WIDGETS_C_API void lui_main_free (LuiMain* main);

/** Handles the window system's events for up to `timeout` seconds: 0
    doesn't wait, and a negative timeout waits until there's an event. */
LUI_WIDGETS_C_API void lui_main_loop (LuiMain* main, double timeout);

/** Whether the loop is running: false before the first lui_main_loop, and
    after lui_main_quit. */
LUI_WIDGETS_C_API bool lui_main_running (const LuiMain* main);

/** Asks the loop to stop. */
LUI_WIDGETS_C_API void lui_main_quit (LuiMain* main);

/** Shows `widget` in a window of its own, which can be resized. */
LUI_WIDGETS_C_API bool lui_main_elevate (LuiMain* main, LuiWidget* widget);

/* Widgets */

/** A widget that does what its callbacks say, and nothing else. It starts
    hidden, with no size. */
LUI_WIDGETS_C_API LuiWidget* lui_widget_new (void);

/** Frees a widget of any kind. It's removed from its parent, its children
    are left without one, and a window it's shown in closes. */
LUI_WIDGETS_C_API void lui_widget_free (LuiWidget* widget);

LUI_WIDGETS_C_API void lui_widget_add (LuiWidget* parent, LuiWidget* child);
LUI_WIDGETS_C_API void lui_widget_remove (LuiWidget* parent, LuiWidget* child);
LUI_WIDGETS_C_API void lui_widget_set_bounds (LuiWidget* widget, int32_t x, int32_t y, int32_t width, int32_t height);
LUI_WIDGETS_C_API void lui_widget_set_size (LuiWidget* widget, int32_t width, int32_t height);
LUI_WIDGETS_C_API int32_t lui_widget_x (const LuiWidget* widget);
LUI_WIDGETS_C_API int32_t lui_widget_y (const LuiWidget* widget);
LUI_WIDGETS_C_API int32_t lui_widget_width (const LuiWidget* widget);
LUI_WIDGETS_C_API int32_t lui_widget_height (const LuiWidget* widget);
LUI_WIDGETS_C_API void lui_widget_set_visible (LuiWidget* widget, bool visible);
LUI_WIDGETS_C_API bool lui_widget_visible (const LuiWidget* widget);
/** Shows each of a widget's children: not the widget itself, and not
    their children. */
LUI_WIDGETS_C_API void lui_widget_show_all (LuiWidget* widget);
LUI_WIDGETS_C_API void lui_widget_repaint (LuiWidget* widget);
/** Sets the color, 0xAARRGGBB, behind a widget that has a window of its own,
    which shows where the widget doesn't draw. It's black at first. Does
    nothing to a widget without a window. */
LUI_WIDGETS_C_API void lui_widget_set_background (LuiWidget* widget, uint32_t argb);

/** Called to draw a widget made with lui_widget_new, with the functions
    of graphics.h. The graphics are only good until it returns. */
typedef void (*LuiPaint) (void* data, LuiGraphics* g);
/** Called with nothing but the user data: when a widget is resized. */
typedef void (*LuiNotify) (void* data);
/** Called for a mouse event on a widget made with lui_widget_new. */
typedef void (*LuiMouse) (void* data, const LuiEvent* event);
/** Called to ask whether a widget made with lui_widget_new takes the
    mouse's events at x and y, in its own coordinates. */
typedef bool (*LuiObstructed) (void* data, int32_t x, int32_t y);
/** Called when a key goes down or comes up while a widget made with
    lui_widget_new has the keyboard's focus. `key` is the character it types,
    such as 'a', or one of the LUI_KEY_ codes for keys that type none, and
    `mods` the modifier keys held, as in LuiEvent. Returns whether the widget
    used it. */
typedef bool (*LuiKey) (void* data, uint32_t key, uint32_t mods);
/** Called with the text typed while a widget made with lui_widget_new has
    the keyboard's focus, as UTF-8, after the keyboard's layout is applied.
    Returns whether the widget used it. */
typedef bool (*LuiText) (void* data, const char* text, uint32_t mods);
/** Called when a widget made with lui_widget_new gets the keyboard's focus,
    with true, and when it loses it, with false. */
typedef void (*LuiFocus) (void* data, bool focused);

/** Codes for keys that type no character. Backspace, Tab, Enter, Escape and
    Delete are their ASCII codes. */
enum {
    LUI_KEY_BACKSPACE = 0x08,
    LUI_KEY_TAB       = 0x09,
    LUI_KEY_ENTER     = 0x0D,
    LUI_KEY_ESCAPE    = 0x1B,
    LUI_KEY_DELETE    = 0x7F,
    LUI_KEY_PAGE_UP   = 0xE031,
    LUI_KEY_PAGE_DOWN = 0xE032,
    LUI_KEY_END       = 0xE033,
    LUI_KEY_HOME      = 0xE034,
    LUI_KEY_LEFT      = 0xE035,
    LUI_KEY_UP        = 0xE036,
    LUI_KEY_RIGHT     = 0xE037,
    LUI_KEY_DOWN      = 0xE038
};

LUI_WIDGETS_C_API void lui_widget_on_paint (LuiWidget* widget, LuiPaint paint, void* data);
LUI_WIDGETS_C_API void lui_widget_on_resized (LuiWidget* widget, LuiNotify resized, void* data);
LUI_WIDGETS_C_API void lui_widget_on_pressed (LuiWidget* widget, LuiMouse pressed, void* data);
LUI_WIDGETS_C_API void lui_widget_on_released (LuiWidget* widget, LuiMouse released, void* data);
LUI_WIDGETS_C_API void lui_widget_on_drag (LuiWidget* widget, LuiMouse drag, void* data);
LUI_WIDGETS_C_API void lui_widget_on_motion (LuiWidget* widget, LuiMouse motion, void* data);
LUI_WIDGETS_C_API void lui_widget_on_enter (LuiWidget* widget, LuiMouse enter, void* data);
LUI_WIDGETS_C_API void lui_widget_on_exit (LuiWidget* widget, LuiMouse exit, void* data);
LUI_WIDGETS_C_API void lui_widget_on_key_down (LuiWidget* widget, LuiKey key_down, void* data);
LUI_WIDGETS_C_API void lui_widget_on_key_up (LuiWidget* widget, LuiKey key_up, void* data);
LUI_WIDGETS_C_API void lui_widget_on_text (LuiWidget* widget, LuiText text, void* data);
LUI_WIDGETS_C_API void lui_widget_on_focus (LuiWidget* widget, LuiFocus focus, void* data);

/** The keyboard goes to one widget in a window at a time: the one with the
    focus. A widget can only take it while it's in a window. */
LUI_WIDGETS_C_API void lui_widget_grab_focus (LuiWidget* widget);
LUI_WIDGETS_C_API void lui_widget_release_focus (LuiWidget* widget);
LUI_WIDGETS_C_API bool lui_widget_focused (const LuiWidget* widget);
/** Without one, a widget takes the mouse's events only where a child it
    shows covers them, so a widget that handles the mouse itself sets one. */
LUI_WIDGETS_C_API void lui_widget_on_obstructed (LuiWidget* widget, LuiObstructed obstructed, void* data);
/** The toolkit's own answer to whether a widget takes the mouse's events at
    x and y: true where a child it shows covers them. A handler set with
    lui_widget_on_obstructed can call it to do what the toolkit does. */
LUI_WIDGETS_C_API bool lui_widget_base_obstructed (LuiWidget* widget, int32_t x, int32_t y);

#ifdef __cplusplus
} /* extern "C" */
#endif
