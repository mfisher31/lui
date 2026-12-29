// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>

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

TEST (GraphicsC, DrawingOnNullDoesNothing) {
    LuiPath* path = lui_path_new();
    lui_graphics_set_color (nullptr, 0xffffffff);
    lui_graphics_set_font_size (nullptr, 10);
    lui_graphics_set_line_width (nullptr, 1);
    lui_graphics_save (nullptr);
    lui_graphics_translate (nullptr, 1, 1);
    lui_graphics_rotate (nullptr, 1);
    lui_graphics_clip (nullptr, 0, 0, 10, 10);
    lui_graphics_fill_rect (nullptr, 0, 0, 10, 10);
    lui_graphics_draw_rect (nullptr, 0, 0, 10, 10);
    lui_graphics_fill_rounded_rect (nullptr, 0, 0, 10, 10, 2);
    lui_graphics_draw_rounded_rect (nullptr, 0, 0, 10, 10, 2);
    lui_graphics_draw_text (nullptr, "a", 0, 0, 10, 10, 0);
    lui_graphics_fill_path (nullptr, path);
    lui_graphics_stroke_path (nullptr, path);
    lui_graphics_draw_image (nullptr, nullptr, 0, 0, 10, 10, 0);
    lui_graphics_restore (nullptr);
    EXPECT_EQ (lui_graphics_text_width (nullptr, "a"), 0);
    EXPECT_EQ (lui_graphics_text_height (nullptr), 0);
    lui_path_free (path);
}

TEST (GraphicsC, MeasuresText) {
    lui::test::Recording context;
    context.ascent          = 9;
    context.descent         = 3;
    context.character_width = 7;
    lui::graphics::Graphics graphics (context);
    auto g = reinterpret_cast<LuiGraphics*> (&graphics);

    EXPECT_EQ (lui_graphics_text_width (g, "abc"), 21);
    EXPECT_EQ (lui_graphics_text_width (g, "abc "), 28); // a space at the end counts
    EXPECT_EQ (lui_graphics_text_width (g, "n\xc3\xa9"), 14);
    EXPECT_EQ (lui_graphics_text_width (g, ""), 0);
    EXPECT_EQ (lui_graphics_text_width (g, nullptr), 0);
    EXPECT_EQ (lui_graphics_text_height (g), 12);
}

TEST (GraphicsC, TextIsPlacedInItsBox) {
    lui::test::Recording context;
    context.ascent          = 9;
    context.descent         = 3;
    context.character_width = 7;
    lui::graphics::Graphics graphics (context);
    auto g = reinterpret_cast<LuiGraphics*> (&graphics);

    lui_graphics_draw_text (g, "ab", 10, 100, 50, 40, 1 | 8);  // left, top
    lui_graphics_draw_text (g, "ab", 10, 100, 50, 40, 4 | 32); // center, middle
    lui_graphics_draw_text (g, "ab", 10, 100, 50, 40, 2 | 16); // right, bottom
    EXPECT_EQ (context.calls, "move_to 10 109\ntext ab\nmove_to 28 123\ntext ab\nmove_to 46 137\ntext ab\n");
}

TEST (GraphicsC, ImagesAreFittedInTheirBox) {
    EXPECT_EQ (lui_image_load ("no such file.png"), nullptr);
    EXPECT_EQ (lui_image_load (nullptr), nullptr);
    lui_image_free (nullptr);

    const std::string path = testing::TempDir() + "lui-graphics-c-test.pgm";
    std::ofstream (path, std::ios::binary) << "P5 20 10 255\n" << std::string (200, '@');
    LuiImage* image = lui_image_load (path.c_str());
    std::remove (path.c_str());
    ASSERT_NE (image, nullptr);
    EXPECT_EQ (lui_image_width (image), 20);
    EXPECT_EQ (lui_image_height (image), 10);

    lui::test::Recording context;
    lui::graphics::Graphics graphics (context);
    auto g           = reinterpret_cast<LuiGraphics*> (&graphics);
    const auto drawn = [&] (double width, double height, int32_t fitment) {
        context.calls.clear();
        lui_graphics_draw_image (g, image, 5, 5, width, height, fitment);
        return context.calls;
    };
    // Its size, then where it's drawn and how big
    EXPECT_EQ (drawn (100, 100, 0), "save\nimage 20 10 5 30 100 50\nrestore\n");
    EXPECT_EQ (drawn (100, 100, 256), "save\nimage 20 10 45 50 20 10\nrestore\n");           // no grow
    EXPECT_EQ (drawn (100, 100, 256 | 1 | 8), "save\nimage 20 10 5 5 20 10\nrestore\n");     // and left, top
    EXPECT_EQ (drawn (100, 100, 64), "save\nimage 20 10 5 5 100 100\nrestore\n");            // stretch
    EXPECT_EQ (drawn (100, 100, 128), "save\nimage 20 10 -45 5 200 100\nrestore\n");         // fill
    EXPECT_EQ (drawn (10, 100, 512), "save\nimage 20 10 0 50 20 10\nrestore\n");             // no shrink
    EXPECT_EQ (drawn (0, 100, 0), "");                                                       // no room
    lui_image_free (image);
}
