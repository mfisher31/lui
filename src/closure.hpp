// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>

#include "heap.hpp"
#include "value.hpp"

namespace lui {

/** A variable that a function captured and that is reassigned after it was
    captured. It lives here instead of in a frame, so the code that declared it
    and every function that captured it share one variable, and it outlives the
    call that declared it. */
struct Cell : GcObject {
    explicit Cell (const Value& v) noexcept
        : GcObject (GcObject::cell), value (v) {}

    Value value;
};

/** A script function at run time: the code, plus what it captured.

    The captures are stored right after the Closure, in the same allocation, so
    reading one is a single load. Each is either a variable's value, copied when
    the closure was made, or a Cell. The resolver decides which: a copy is
    enough when the variable can't change after it was captured.

    A function that captures nothing has no Closure made for it: every
    evaluation uses the one in its syntax tree node, Function::shared, which
    is fixed, so the collector leaves it alone. */
struct Closure : GcObject {
    explicit Closure (const Function* f = nullptr, uint32_t captures = 0, bool is_fixed = false) noexcept
        : GcObject (GcObject::closure, is_fixed), function (f), count (captures) {}

    const Function* function { nullptr };
    uint32_t count { 0 }; // how many captures follow: kept here, since the function's syntax tree may be freed first

    const Value* captures() const noexcept { return reinterpret_cast<const Value*> (this + 1); }
    Value* captures() noexcept { return reinterpret_cast<Value*> (this + 1); }

    /** The bytes a closure with `count` captures takes. */
    static constexpr std::size_t size_for (std::size_t count) noexcept {
        return sizeof (Closure) + count * sizeof (Value);
    }

    /** Makes a closure in `heap` with room for `count` captures, all nil. */
    static Closure* create (Heap& heap, const Function* function, std::size_t count) {
        void* memory     = heap.allocate (size_for (count));
        Closure* closure = new (memory) Closure (function, static_cast<uint32_t> (count));
        std::uninitialized_default_construct_n (closure->captures(), count);
        heap.add (closure);
        return closure;
    }
};

static_assert (alignof (Value) <= alignof (Closure) && sizeof (Closure) % alignof (Value) == 0);
static_assert (std::is_trivially_destructible_v<Closure> && std::is_trivially_destructible_v<Value>);

} // namespace lui
