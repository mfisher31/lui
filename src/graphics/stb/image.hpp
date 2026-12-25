// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include <stb/stb_image.h>

#include <lui/graphics/image.hpp>

namespace lui::graphics {
namespace stb {

/** Prepare for loading. STB doesn't seem to have a way to determine
    after loading if it is pre-multipled or not.  It does have a way
    to force unpremultiplied.  This is set true, then premultiply done
    manually.
*/
static inline void prepare_load() {
    stbi_set_flip_vertically_on_load (false);
    stbi_set_unpremultiply_on_load (true);
}

/** Turns 4 channel output from STBI, R-G-B-A, into the premultiplied ARGB
    lui::graphics::Image has. */
static inline void rgba_to_premultiplied_argb (uint8_t* image, size_t size) {
    for (size_t i = 0; i < size; i += 4) {
        // R-G-B-A -> B-G-R-A
        std::swap (image[i + 0], image[i + 2]);
        for (size_t j = i; j < i + 3; ++j)
            image[j] = (uint8_t) ((image[j] * image[i + 3] + 127) / 255);
    }
}

/** Finishes what STBI loaded, which is null if it couldn't. STBI is always
    asked for 4 channels, whatever the file has: grey, or color without
    alpha. */
static inline uint8_t* finish_load (uint8_t* image, int& width, int& height) {
    if (image == nullptr) {
        width = height = 0;
        return nullptr;
    }
    rgba_to_premultiplied_argb (image, size_t (4) * size_t (width) * size_t (height));
    return image;
}

static inline uint8_t* load_memory (const uint8_t* buffer, uint32_t size, int& width, int& height) {
    prepare_load();
    int channels = 0;
    return finish_load (stbi_load_from_memory (buffer, (int) size, &width, &height, &channels, 4), width, height);
}

static inline uint8_t* load_file (std::string_view filename, int& width, int& height) {
    prepare_load();
    int channels = 0;
    return finish_load (stbi_load (std::string (filename).c_str(), &width, &height, &channels, 4), width, height);
}

class Pixels : public lui::graphics::Pixels {
public:
    Pixels() : lui::graphics::Pixels() {}
    Pixels (std::string_view filename) { 
        _data = stb::load_file (filename, _width, _height);
    }
    
    Pixels (const uint8_t* data, uint32_t size) {
        _data = stb::load_memory (data, size, _width, _height);
    }

    ~Pixels() { free_data(); }

    uint8_t* data() noexcept override { return _data; }
    int width() const noexcept override { return _width; }
    int height() const noexcept override { return _height; }
    int stride() const noexcept override { return 4 * _width; }
    PixelFormat format() const noexcept override { return PixelFormat::ARGB32; }

private:
    uint8_t* _data { nullptr };
    int _width { 0 };
    int _height { 0 };

    void free_data() {
        _width = _height = 0;
        if (_data)
            stbi_image_free (_data);
        _data = nullptr;
    }
};

} // namespace stb
} // namespace lui::graphics
