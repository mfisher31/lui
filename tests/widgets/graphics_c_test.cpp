// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <gtest/gtest.h>

#include <lui/graphics/graphics.h>

// The C functions for paths. Drawing needs graphics from a window, so the
// widgets demo and examples cover it.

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
