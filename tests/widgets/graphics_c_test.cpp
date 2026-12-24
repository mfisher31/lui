// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <gtest/gtest.h>

#include <lui/graphics/graphics.h>

#include "recording.hpp"

// The C functions for paths, and for what reaches the drawing context. What's
// drawn needs a window, so the widgets examples cover it.

TEST (GraphicsC, PathsHoldWhatsAdded) {
    LuiPath* path = lui_path_new();
    EXPECT_EQ (lui_path_size (path), 0);

    lui_path_move_to (path, 0, 0);
    lui_path_line_to (path, 10, 0);
    lui_path_quad_to (path, 10, 10, 0, 10);
    lui_path_close (path);
    const int32_t drawn = lui_path_size (path);
    EXPECT_GT (drawn, 0);

    // An ellipse adds more to what's there
    lui_path_add_ellipse (path, 0, 0, 20, 10);
    EXPECT_GT (lui_path_size (path), drawn);

    lui_path_clear (path);
    EXPECT_EQ (lui_path_size (path), 0);
    lui_path_free (path);
}

TEST (GraphicsC, FreeingNullDoesNothing) {
    lui_path_free (nullptr);
}


TEST (GraphicsC, SaveRestoreAndTransformsReachTheContext) {
    lui::test::Recording context;
    lui::graphics::Graphics graphics (context);
    auto g = reinterpret_cast<LuiGraphics*> (&graphics);

    lui_graphics_save (g);
    lui_graphics_translate (g, 10, 20);
    lui_graphics_rotate (g, 3.14159265358979 / 2);
    lui_graphics_clip (g, 1, 2, 30, 40);
    lui_graphics_restore (g);
    EXPECT_EQ (context.calls, "save\ntranslate 10 20\nrotate 1.57\nclip 1 2 30 40\nrestore\n");
}
