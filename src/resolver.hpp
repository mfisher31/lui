#pragma once

#include "syntaxtree.hpp"

namespace lui {

/** Works out where every variable lives, after parsing and before running.

    Each function, and the program itself, gets a frame: an array of slots
    holding its parameters and local variables. The resolver gives every
    `var` declaration inside a block or function a slot number, and points
    every use of a name at the slot it refers to, so the interpreter reads
    and writes variables by index instead of looking up names.

    A name that isn't a local in scope is a global: a top-level variable.
    The interpreter numbers globals as they're defined, and a binding for one
    gets its number the first time the interpreter runs it. `var` at the top level of a program
    (outside any block) declares a global, so it stays defined after the
    program ends and is visible to functions and to later programs.

    Scope rules:
    - A local is visible from its declaration to the end of its block, and
      shadows any variable with the same name outside it.
    - A declaration's initializer is resolved before the name is declared:
      in `var x = x + 1` the `x` on the right is the outer one.
    - A function sees its parameters, its own locals, the globals, and the
      locals of the code around it that are in scope where it's written.
    - `function name () ... end` declares the name first, so a local function
      can call itself. `var name = function () ... end` doesn't: there the name
      means the outer one inside the function, like any initializer.
    - Slots are reused: when a block ends, the next declarations take over
      its slots.

    Captures: a local that a function uses from the code around it outlives the
    frame it's in, so the function's closure captures it. There are two ways,
    and scripts can't tell them apart:
    - If the variable can't change once it has been captured, its value is
      copied into the closure. Reading it is as cheap as reading a local.
    - Otherwise the variable lives in a Cell, which its frame and every closure
      that captured it point to, so they all see each change.

    A variable needs a cell if it's captured, and then an assignment can still
    run: one written after the capture or inside a function that captured it,
    or any assignment if the capture is in a loop that the variable is declared
    outside of, since the loop can go round to it again. */
namespace resolver {

/** Resolves a whole program. */
void resolve (Program& program);

/** Resolves an expression run on its own, at the top level. */
void resolve (Expr& expr);

} // namespace resolver

} // namespace lui
