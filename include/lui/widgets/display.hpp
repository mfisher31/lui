// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <lui/graphics/rectangle.hpp>
#include <lui/widgets/export.hpp>

namespace lui::widgets {
using namespace lui::graphics;

struct LUI_WIDGETS_API Display {
    bool primary { false };
    double scale { 1.0 };
    double dpi { 96.0 };
};

} // namespace lui::widgets
