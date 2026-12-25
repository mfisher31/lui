// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include <lui/graphics/graphics.hpp>

namespace lui::test {

// A drawing context that writes down what it's asked to do, a line for each
// call, so a test can check what was drawn without a window. Numbers are
// written with at most two decimals, and colors as AARRGGBB.
class Recording : public lui::graphics::DrawingContext {
public:
    std::string calls;

    // The size of the text it says it draws: each character is as wide as the
    // next
    double ascent { 0 }, descent { 0 }, character_width { 0 };

    double device_scale() const noexcept override { return 1.0; }
    void save() override { write ("save"); }
    void restore() override { write ("restore"); }
    void set_line_width (double width) override { write ("line_width", width); }
    void clear_path() override {}
    void move_to (double x, double y) override { write ("move_to", x, y); }
    void line_to (double x, double y) override { write ("line_to", x, y); }
    void quad_to (double, double, double, double) override { write ("quad_to"); }
    void cubic_to (double, double, double, double, double, double) override { write ("cubic_to"); }
    void close_path() override { write ("close"); }
    void fill() override { write ("fill"); }
    void stroke() override { write ("stroke"); }
    void translate (double dx, double dy) override { write ("translate", dx, dy); }

    // A rotation, written as its angle in radians
    void transform (const lui::graphics::Transform& m) override { write ("rotate", std::atan2 (m.m10, m.m00)); }

    void clip (const lui::graphics::Rectangle<int>& r) override { write ("clip", r.x, r.y, r.width, r.height); }
    void exclude_clip (const lui::graphics::Rectangle<int>&) override {}
    lui::graphics::Rectangle<int> last_clip() const override { return {}; }
    lui::graphics::Font font() const noexcept override { return _font; }
    void set_font (const lui::graphics::Font& font) override {
        _font = font;
        write ("font", font.height());
    }
    void set_fill (const lui::graphics::Fill& fill) override {
        const auto c = fill.color();
        char hex[16];
        std::snprintf (hex, sizeof (hex), "%02x%02x%02x%02x", c.alpha(), c.red(), c.green(), c.blue());
        calls += std::string ("color ") + hex + "\n";
    }
    void fill_rect (const lui::graphics::Rectangle<double>& r) override { write ("fill_rect", r.x, r.y, r.width, r.height); }
    lui::graphics::FontMetrics font_metrics() const noexcept override { return { ascent, descent, ascent + descent, 0, 0 }; }
    lui::graphics::TextMetrics text_metrics (std::string_view text) const noexcept override {
        // What's inked stops at the last character that isn't a space
        const auto inked = text.substr (0, text.find_last_not_of (' ') + 1);
        return { width_of (inked), ascent, 0, 0, width_of (text), 0 };
    }
    bool show_text (std::string_view text) override {
        calls += "text " + std::string (text) + "\n";
        return true;
    }

    // An image's size, where it's drawn, and how big it's drawn
    void draw_image (lui::graphics::Image i, lui::graphics::Transform m) override {
        write ("image", i.width(), i.height(), m.m02, m.m12, i.width() * m.m00, i.height() * m.m11);
    }

private:
    lui::graphics::Font _font;

    // Bytes that continue a UTF-8 character aren't counted
    double width_of (std::string_view text) const noexcept {
        double width = 0;
        for (const char c : text)
            width += (static_cast<unsigned char> (c) & 0xC0) != 0x80 ? character_width : 0;
        return width;
    }

    static std::string number (double value) {
        char text[32];
        std::snprintf (text, sizeof (text), "%.2f", std::round (value * 100) / 100 + 0.0);
        std::string s = text;
        while (s.back() == '0')
            s.pop_back();
        if (s.back() == '.')
            s.pop_back();
        return s;
    }

    template <typename... Numbers>
    void write (std::string_view call, Numbers... numbers) {
        calls += call;
        ((calls += " " + number (double (numbers))), ...);
        calls += "\n";
    }
};

} // namespace lui::test
