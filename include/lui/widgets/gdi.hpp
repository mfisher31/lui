// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/main.hpp>

namespace lui::widgets {
using namespace lui::graphics;

class Main;
class Widget;

/** The Windows GDI graphics backend.
    Using this backend requires Windows and links to GDI.

    @ingroup widgets
    @ingroup graphics
    @headerfile lui/widgets/gdi.hpp 
*/
struct LUI_WIDGETS_API GDI : public Backend {
    GDI() : Backend ("GDI") {}
    std::unique_ptr<View> create_view (Main& c, Widget& w) override;
};

} // namespace lui::widgets
