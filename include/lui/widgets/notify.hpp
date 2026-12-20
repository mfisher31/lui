// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstdint>

namespace lui::widgets {

/** A type of notification
    @ingroup widgets
    @headerfile lui/widgets/slider.hpp
 */
enum class Notify : uint32_t {
    NONE = 0, ///< Don't send any notification
    SYNC,     ///< Send notification sync
    ASYNC     ///< Send notification async
};

} // namespace lui::widgets
