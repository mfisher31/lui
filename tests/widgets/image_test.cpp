// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include <lui/graphics/image.hpp>

using lui::graphics::Image;

namespace {
// Images in PGM and PPM, whose pixels are written as they are after a short
// header, so a test can say what's in them
Image load (std::string_view bytes) {
    return Image::load (reinterpret_cast<const uint8_t*> (bytes.data()), static_cast<uint32_t> (bytes.size()));
}

uint32_t pixel (Image& image, int x, int y) {
    uint32_t argb;
    std::memcpy (&argb, image.data() + y * image.stride() + x * 4, 4);
    return argb;
}

// Two pixels: 0x80ff8000, half see-through orange, and one that's invisible
const uint8_t see_through_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x06, 0x00, 0x00, 0x00, 0xf4, 0x22, 0x7f, 0x8a, 0x00, 0x00, 0x00,
    0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xdf, 0xc0, 0xd0,
    0xc0, 0xc9, 0xc9, 0xc9, 0x00, 0x00, 0x0e, 0x52, 0x02, 0x1b, 0x51, 0x86,
    0xde, 0x1a, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42,
    0x60, 0x82
};
} // namespace

// Every image becomes ARGB, whatever the file has
TEST (Image, Color) {
    auto image = load (std::string_view ("P6 2 1 255\n\xff\x80\x00\x01\x02\x03", 17));
    ASSERT_TRUE (image.valid());
    EXPECT_EQ (image.width(), 2);
    EXPECT_EQ (image.height(), 1);
    EXPECT_EQ (image.stride(), 8);
    EXPECT_EQ (pixel (image, 0, 0), 0xffff8000);
    EXPECT_EQ (pixel (image, 1, 0), 0xff010203);
}

TEST (Image, Grey) {
    auto image = load ("P5 3 2 255\n@ABCDE");
    ASSERT_TRUE (image.valid());
    EXPECT_EQ (image.stride(), 12);
    EXPECT_EQ (pixel (image, 0, 0), 0xff404040);
    EXPECT_EQ (pixel (image, 2, 1), 0xff454545);
}

// Colors are multiplied by their alpha
TEST (Image, SeeThrough) {
    auto image = Image::load (see_through_png, sizeof (see_through_png));
    ASSERT_TRUE (image.valid());
    EXPECT_EQ (pixel (image, 0, 0), 0x80804000);
    EXPECT_EQ (pixel (image, 1, 0), 0x00000000);
}

TEST (Image, WhatIsntAnImageIsInvalid) {
    EXPECT_FALSE (load ("not an image").valid());
    EXPECT_FALSE (Image::load ("no such file.png").valid());
    EXPECT_FALSE (Image().valid());
}
