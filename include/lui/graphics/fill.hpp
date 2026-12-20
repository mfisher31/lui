// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/graphics/color.hpp>
#include <lui/graphics/export.hpp>
#include <lui/graphics/image.hpp>

namespace lui::graphics {

/** A type of Fill used by DrawingContext
    i.e. fill Solid, Image, Gradient.
    @ingroup graphics
    @headerfile lui/graphics/fill.hpp
 */
class LUI_GRAPHICS_API Fill {
public:
    Fill() = default;
    void set_color (Color c) {
        _color = c;
    }

    [[nodiscard]] Color color() const noexcept { return _color; }
    [[nodiscard]] bool is_color() const noexcept { return true; }

    Fill (const Color& color) {
        set_color (color);
    }

    Fill (const Fill& o) { operator= (o); }
    Fill& operator= (const Fill& o) {
        _color = o._color;
        return *this;
    }

private:
    Color _color;
};

} // namespace lui::graphics
