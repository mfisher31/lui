// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <set>

#include <lui/graphics/color.hpp>
#include <lui/graphics/graphics.hpp>
#include <lui/widgets/weak_ref.hpp>

namespace lui::widgets {
using namespace lui::graphics;

class Entry;
class Widget;

/** ColorID's for theming
    @ingroup widgets
    @headerfile lui/widgets/style.hpp
*/
struct ColorID final {
    ColorID()  = delete;
    ~ColorID() = delete;
    enum : int {
        BACKGROUND = 1,
        FOREGROUND,

        VIEW_BACKGROUND
    };
};

/** Style used to draw common widgets.
    @ingroup widgets
    @headerfile lui/widgets/style.hpp
*/
class LUI_WIDGETS_API Style {
public:
    Style();

    virtual ~Style();

    /** Set a color by ID
        @param ID The ColorID to set.
        @param color The Color to associate.
    */
    void set_color (int ID, Color color);

    /** Find a mapped color ID.
        @param ID the ColorID to look for
        @returns The Color.  Will be 0 if not found
    */
    [[nodiscard]] Color find_color (int ID) const noexcept;

    // clang-format off
    virtual void draw_entry_background (Graphics& g, Entry& entry, Bounds bounds) =0;
    virtual void draw_entry_outline (Graphics& g, Entry& entry, Bounds bounds) =0;
    // clang-format on

private:
    struct ColorItem {
        int ID;
        Color color;
        bool operator== (const ColorItem& o) const noexcept { return ID == o.ID; }
        bool operator< (const ColorItem& o) const noexcept { return ID < o.ID; }
        bool operator> (const ColorItem& o) const noexcept { return ID > o.ID; }
    };

    std::set<ColorItem> _colors;
    LUI_WEAK_REFABLE (Style)
    Style (const Style&)            = delete;
    Style& operator= (const Style&) = delete;
};

} // namespace lui::widgets
