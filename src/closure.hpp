#pragma once

#include <cstddef>
#include <memory>
#include <new>

#include "value.hpp"

/** A variable that a function captured and that is reassigned after it was
    captured. It lives here instead of in a frame, so the code that declared it
    and every function that captured it share one variable, and it outlives the
    call that declared it. */
struct Cell {
    Value value;
    Cell* next { nullptr }; // the interpreter's list of every cell
};

/** A script function at run time: the code, plus what it captured.

    The captures are stored right after the Closure, in the same allocation, so
    reading one is a single load. Each is either a variable's value, copied when
    the closure was made, or a Cell. The resolver decides which: a copy is
    enough when the variable can't change after it was captured.

    How many there are is function->captures.size(). A function that captures
    nothing has no Closure made for it: every evaluation uses the one in its
    syntax tree node, Function::shared. */
struct Closure {
    const Function* function { nullptr };
    Closure* next { nullptr }; // the interpreter's list of every closure it made

    const Value* captures() const noexcept { return reinterpret_cast<const Value*> (this + 1); }
    Value* captures() noexcept { return reinterpret_cast<Value*> (this + 1); }

    /** Makes a closure with room for `count` captures, all nil. Free it with destroy(). */
    static Closure* create (const Function* function, std::size_t count) {
        void* memory     = ::operator new (sizeof (Closure) + count * sizeof (Value));
        Closure* closure = new (memory) Closure { function };
        std::uninitialized_default_construct_n (closure->captures(), count);
        return closure;
    }

    // Values and Closures have no destructor to run
    static void destroy (Closure* closure) noexcept { ::operator delete (closure); }
};

static_assert (alignof (Value) <= alignof (Closure) && sizeof (Closure) % alignof (Value) == 0);
static_assert (std::is_trivially_destructible_v<Closure> && std::is_trivially_destructible_v<Value>);
