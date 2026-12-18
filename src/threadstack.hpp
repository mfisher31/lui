#pragma once

#include <cstddef>

/** The lowest address of the calling thread's stack: the stack grows down
    toward it, and the thread crashes if it goes past. Null if the platform
    can't tell. */
const std::byte* thread_stack_end() noexcept;
