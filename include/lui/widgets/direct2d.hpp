// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/main.hpp>

namespace lui::widgets {
using namespace lui::graphics;

class Main;
class Widget;

/** The Direct2D graphics backend.
    Using this backend requires Windows and links to Direct2D and DirectWrite.

    @ingroup widgets
    @ingroup graphics
    @headerfile lui/direct2d.hpp 
*/
struct LUI_WIDGETS_API Direct2D : public Backend {
    Direct2D() : Backend ("Direct2D") {}
    std::unique_ptr<View> create_view (Main& c, Widget& w) override;
};

} // namespace lui::widgets
