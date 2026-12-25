/* SPDX-FileCopyrightText: 2026 Michael Fisher
   SPDX-License-Identifier: ISC */

/** @file graphics.h
    lui-graphics-c: lui-graphics as C functions, for code that can call C
    but not C++, such as Lui's own `graphics` module.

    A LuiGraphics draws on whatever made it: lui-widgets-c gives one to a
    widget's paint callback, good until the callback returns. Colors are
    0xAARRGGBB, and justify takes the flags of lui::graphics::Justify: left
    1, right 2, center 4, top 8, bottom 16, middle 32. */

#pragma once

#include <stdint.h>

#if defined(_WIN32)
#    if defined(LUI_GRAPHICS_C_BUILDING)
#        define LUI_GRAPHICS_C_API __declspec(dllexport)
#    else
#        define LUI_GRAPHICS_C_API __declspec(dllimport)
#    endif
#else
#    define LUI_GRAPHICS_C_API __attribute__ ((visibility ("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LuiGraphics LuiGraphics;
typedef struct LuiPath LuiPath;

/* Drawing */

LUI_GRAPHICS_C_API void lui_graphics_set_color (LuiGraphics* g, uint32_t argb);
LUI_GRAPHICS_C_API void lui_graphics_set_font_size (LuiGraphics* g, double height);
LUI_GRAPHICS_C_API void lui_graphics_set_line_width (LuiGraphics* g, double width);

/** Saves the color, line width, font, origin, rotation and clip, which the
    next lui_graphics_restore puts back. Saves nest. */
LUI_GRAPHICS_C_API void lui_graphics_save (LuiGraphics* g);
LUI_GRAPHICS_C_API void lui_graphics_restore (LuiGraphics* g);
/** Moves the origin by dx and dy, so what's drawn next is drawn that much
    further right and down. */
LUI_GRAPHICS_C_API void lui_graphics_translate (LuiGraphics* g, double dx, double dy);
/** Rotates what's drawn next about the origin, by `radians` clockwise. */
LUI_GRAPHICS_C_API void lui_graphics_rotate (LuiGraphics* g, double radians);
/** Limits what's drawn next to the part of the rectangle inside the current
    clip. */
LUI_GRAPHICS_C_API void lui_graphics_clip (LuiGraphics* g, double x, double y, double width, double height);
LUI_GRAPHICS_C_API void lui_graphics_fill_rect (LuiGraphics* g, double x, double y, double width, double height);
LUI_GRAPHICS_C_API void lui_graphics_draw_rect (LuiGraphics* g, double x, double y, double width, double height);
LUI_GRAPHICS_C_API void lui_graphics_fill_rounded_rect (LuiGraphics* g, double x, double y, double width, double height, double corner);
LUI_GRAPHICS_C_API void lui_graphics_draw_rounded_rect (LuiGraphics* g, double x, double y, double width, double height, double corner);
LUI_GRAPHICS_C_API void lui_graphics_draw_text (LuiGraphics* g, const char* text, double x, double y, double width, double height, uint32_t justify);
/** How far drawing `text` in the current font moves along the line, spaces at
    its end included: where text drawn straight after it would start. */
LUI_GRAPHICS_C_API double lui_graphics_text_width (LuiGraphics* g, const char* text);
/** The height of a line of text in the current font. */
LUI_GRAPHICS_C_API double lui_graphics_text_height (LuiGraphics* g);
LUI_GRAPHICS_C_API void lui_graphics_fill_path (LuiGraphics* g, const LuiPath* path);
LUI_GRAPHICS_C_API void lui_graphics_stroke_path (LuiGraphics* g, const LuiPath* path);

/* Paths */

LUI_GRAPHICS_C_API LuiPath* lui_path_new (void);
LUI_GRAPHICS_C_API void lui_path_free (LuiPath* path);
LUI_GRAPHICS_C_API void lui_path_clear (LuiPath* path);
/** How many floats the path holds: 0 for an empty path. */
LUI_GRAPHICS_C_API int32_t lui_path_size (const LuiPath* path);
LUI_GRAPHICS_C_API void lui_path_move_to (LuiPath* path, double x, double y);
LUI_GRAPHICS_C_API void lui_path_line_to (LuiPath* path, double x, double y);
LUI_GRAPHICS_C_API void lui_path_quad_to (LuiPath* path, double x1, double y1, double x2, double y2);
LUI_GRAPHICS_C_API void lui_path_close (LuiPath* path);
LUI_GRAPHICS_C_API void lui_path_add_ellipse (LuiPath* path, double x, double y, double width, double height);

#ifdef __cplusplus
} /* extern "C" */
#endif
