// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/graphics/graphics.hpp>
#include <lui/widgets/style.hpp>

namespace lui::widgets::detail {
using namespace lui::graphics;

class DefaultStyle : public Style {
public:
    DefaultStyle() {
        // orange
        set_color (ColorID::FOREGROUND, Color (0xFF, 0xA4, 0x00, 255));

        set_color (ColorID::VIEW_BACKGROUND, Color (0xff000000));
    }

    ~DefaultStyle() {}

    void draw_entry_background (Graphics& g, Entry& entry, Bounds bounds) override {
        (void) entry;
        g.set_color (0xff000000);
        g.fill_rect (bounds);
    }

    void draw_entry_outline (Graphics& g, Entry& entry, Bounds bounds) override {
        (void) entry;
        g.set_color (Color (0xff000000).brighter());
        g.context().set_line_width (3.0);
        g.draw_rect (bounds);
    }
};

} // namespace lui::widgets::detail
