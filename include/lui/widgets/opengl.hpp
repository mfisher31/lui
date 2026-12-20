// SPDX-FileCopyrightText: 2024 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/widgets/export.hpp>
#include <lui/widgets/main.hpp>

namespace lui::widgets {
using namespace lui::graphics;

class Main;
class Widget;

/** The OpenGL graphics backend.
    Using this backend requires linking with NanoVG

    @ingroup widgets
    @ingroup graphics
    @headerfile lui/widgets/opengl.hpp 
*/
struct LUI_WIDGETS_API OpenGL : public Backend {
    OpenGL() : Backend ("OpenGL") {}
    std::unique_ptr<View> create_view (Main& c, Widget& w) override;
};

} // namespace lui::widgets
