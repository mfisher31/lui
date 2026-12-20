// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <memory>

#include "threadstack.hpp"
#include "value.hpp"

namespace lui {

/** The values of every call in progress: each frame's slots, one frame after
    another, with the arguments of the calls being prepared in between, and
    the values expressions are still using. Every engine runs on one.

    The size is fixed, so calls never allocate and pointers into it stay
    good. It's left uninitialized: only the slots below `top` hold values,
    and the memory above it isn't touched.

    An engine keeps its own copy of the top while it runs, and brings `top`
    up to date wherever the collector can run, which reads the values from
    `bottom` up to `top`. */
struct CallStack {
    static constexpr std::size_t size = std::size_t { 1 } << 18; // in values: 4 MB

    CallStack()                             = default;
    CallStack (const CallStack&)            = delete;
    CallStack& operator= (const CallStack&) = delete;

    std::unique_ptr<std::byte[]> memory { std::make_unique_for_overwrite<std::byte[]> (size * sizeof (Value)) };
    Value* const bottom { reinterpret_cast<Value*> (memory.get()) };
    Value* top { bottom }; // one past the last slot in use

    // Script calls nest on the C++ stack: a call past this limit throws
    // instead of crashing. Set for the thread that runs the script.
    StackLimit limit;

    // Checked pushes and frames stop this far short of the end, so there's
    // always room to root values without checking. Expressions nest at most
    // 200 levels, and each level roots at most 3 values, so one function
    // body roots fewer than 600 between two checked pushes.
    static constexpr std::size_t root_headroom = 1024;
    Value* const limit_slot { bottom + size - root_headroom };

    // The bytes of the fixed-size arrays local to the calls in progress: each
    // call takes what its function's arrays need on entry, after its
    // caller's, and gives it back when it returns. It's a fixed size too, so
    // making an array never allocates.
    static constexpr std::size_t fixed_size = std::size_t { 1 } << 20; // 1 MB
    std::unique_ptr<std::byte[]> fixed_memory { std::make_unique_for_overwrite<std::byte[]> (fixed_size) };
    std::size_t fixed_used { 0 };
};

} // namespace lui
