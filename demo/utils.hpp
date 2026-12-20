// SPDX-FileCopyrightText: 2019 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <vector>

namespace lui::widgets {
namespace demo {

template <class Wgt>
static inline void delete_widgets (std::vector<Wgt*>& vec) {
    for (auto w : vec)
        delete w;
    vec.clear();
    vec.shrink_to_fit();
}

} // namespace demo
} // namespace lui::widgets
