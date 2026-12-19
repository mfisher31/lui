// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

#if defined(_MSC_VER)
#    include <intrin.h>
#endif

namespace lui {

/** The lowest address of the calling thread's stack: the stack grows down
    toward it, and the thread crashes if it goes past. Null if the platform
    can't tell. */
const std::byte* thread_stack_end() noexcept;

/** Tells recursive code when the stack of the thread that made it is nearly
    used up, so it can throw an error instead of crashing. It leaves 128 KB
    for the code that runs between two checks and for throwing the error, or
    half of what was left when it was made, on a small stack. */
class StackLimit {
public:
    StackLimit() noexcept {
        static constexpr std::uintptr_t reserve = 128 * 1024;
        const auto end                          = reinterpret_cast<std::uintptr_t> (thread_stack_end());
        if (end != 0)
            _floor = end + std::min (reserve, (here() - end) / 2);
    }

    /** True once the stack has grown past the limit. */
    bool reached() const noexcept { return here() < _floor; }

private:
    // Addresses are compared as integers: comparing pointers to unrelated
    // objects isn't defined. 0 if the stack's end isn't known.
    std::uintptr_t _floor { 0 };

    // Roughly where the stack is now
    static std::uintptr_t here() noexcept {
#if defined(_MSC_VER)
        return reinterpret_cast<std::uintptr_t> (_AddressOfReturnAddress());
#else
        return reinterpret_cast<std::uintptr_t> (__builtin_frame_address (0));
#endif
    }
};

} // namespace lui
