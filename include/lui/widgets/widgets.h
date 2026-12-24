/* SPDX-FileCopyrightText: 2026 Michael Fisher
   SPDX-License-Identifier: ISC */

/** @file widgets.h
    lui-widgets-c: lui-widgets as C functions, for code that can call C but
    not C++, such as Lui's own `widgets` module.

    Every widget is a LuiWidget, whatever kind it is. A function for one
    kind of widget, such as lui_button_set_text, does nothing to a widget
    of another kind.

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

/** Called to draw a widget made with lui_widget_new, with the functions
    of graphics.h. The graphics are only good until it returns. */
typedef void (*LuiPaint) (void* data, LuiGraphics* g);
/** Called with nothing but the user data: when a widget is resized, a
    button clicked, or a slider's value changed. */
typedef void (*LuiNotify) (void* data);
/** Called for a mouse event on a widget made with lui_widget_new. */
typedef void (*LuiMouse) (void* data, const LuiEvent* event);
/** Called to ask whether a widget made with lui_widget_new takes the
    mouse's events at x and y, in its own coordinates. */
typedef bool (*LuiObstructed) (void* data, int32_t x, int32_t y);

LUI_WIDGETS_C_API void lui_widget_on_paint (LuiWidget* widget, LuiPaint paint, void* data);
LUI_WIDGETS_C_API void lui_widget_on_resized (LuiWidget* widget, LuiNotify resized, void* data);
LUI_WIDGETS_C_API void lui_widget_on_pressed (LuiWidget* widget, LuiMouse pressed, void* data);
LUI_WIDGETS_C_API void lui_widget_on_released (LuiWidget* widget, LuiMouse released, void* data);
LUI_WIDGETS_C_API void lui_widget_on_drag (LuiWidget* widget, LuiMouse drag, void* data);
LUI_WIDGETS_C_API void lui_widget_on_motion (LuiWidget* widget, LuiMouse motion, void* data);
LUI_WIDGETS_C_API void lui_widget_on_enter (LuiWidget* widget, LuiMouse enter, void* data);
LUI_WIDGETS_C_API void lui_widget_on_exit (LuiWidget* widget, LuiMouse exit, void* data);
/** Without one, a widget takes the mouse's events only where a child it
    shows covers them, so a widget that handles the mouse itself sets one. */
LUI_WIDGETS_C_API void lui_widget_on_obstructed (LuiWidget* widget, LuiObstructed obstructed, void* data);
/** The toolkit's own answer to whether a widget takes the mouse's events at
    x and y: true where a child it shows covers them. A handler set with
    lui_widget_on_obstructed can call it to do what the toolkit does. */
LUI_WIDGETS_C_API bool lui_widget_base_obstructed (LuiWidget* widget, int32_t x, int32_t y);

/* Built-in widgets */

/** A button that shows `text`. */
LUI_WIDGETS_C_API LuiWidget* lui_text_button_new (const char* text);
LUI_WIDGETS_C_API void lui_button_set_text (LuiWidget* button, const char* text);
LUI_WIDGETS_C_API void lui_button_on_clicked (LuiWidget* button, LuiNotify clicked, void* data);

/** A slider and a dial: each holds a value in a range, 0 to 1 at first. */
LUI_WIDGETS_C_API LuiWidget* lui_slider_new (void);
LUI_WIDGETS_C_API LuiWidget* lui_dial_new (void);
LUI_WIDGETS_C_API void lui_ranged_set_range (LuiWidget* ranged, double min, double max);
LUI_WIDGETS_C_API double lui_ranged_value (const LuiWidget* ranged);
/** Sets the value, without calling the value-changed callback. */
LUI_WIDGETS_C_API void lui_ranged_set_value (LuiWidget* ranged, double value);
LUI_WIDGETS_C_API void lui_ranged_on_value_changed (LuiWidget* ranged, LuiNotify changed, void* data);

/** A box to type a line of text into. */
LUI_WIDGETS_C_API LuiWidget* lui_entry_new (void);

#ifdef __cplusplus
} /* extern "C" */
#endif
