// SPDX-FileCopyrightText: 2024 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/main.hpp>

namespace lui::widgets {
using namespace lui::graphics;

class Main;
class Widget;

/** The CoreGraphics graphics backend.
    Using this backend requires macOS and links to CoreGraphics framework.

    @ingroup widgets
    @ingroup graphics
    @headerfile lui/widgets/core_graphics.hpp 
*/
struct LUI_WIDGETS_API CoreGraphics : public Backend {
    CoreGraphics() : Backend ("CoreGraphics") {}
    std::unique_ptr<View> create_view (Main& c, Widget& w) override;
};

} // namespace lui::widgets
