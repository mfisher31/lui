// SPDX-FileCopyrightText: 2024 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/main.hpp>

namespace lui::widgets {
using namespace lui::graphics;

class Main;
class Widget;

/** The Vulkan graphics backend.
    Using this backend requires linking with lvtk-cairo-3.0

    @ingroup widgets
    @ingroup graphics
    @headerfile lui/widgets/cairo.hpp 
*/
struct LUI_WIDGETS_API Cairo : public Backend {
    Cairo() : Backend ("Cairo") {}
    std::unique_ptr<View> create_view (Main& c, Widget& w) override;
};

} // namespace lui::widgets
