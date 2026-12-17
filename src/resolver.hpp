#pragma once

#include "syntaxtree.hpp"

/** Works out where every variable lives, after parsing and before running.

    Each function, and the program itself, gets a frame: an array of slots
    holding its parameters and local variables. The resolver gives every
    `var` declaration inside a block or function a slot number, and points
    every use of a name at the slot it refers to, so the interpreter reads
    and writes variables by index instead of looking up names.

    A name that isn't a local in scope is a global: a top-level variable,
    looked up by name when the code runs. `var` at the top level of a program
    (outside any block) declares a global, so it stays defined after the
    program ends and is visible to functions and to later programs.

    Scope rules:
    - A local is visible from its declaration to the end of its block, and
      shadows any variable with the same name outside it.
    - A declaration's initializer is resolved before the name is declared:
      in `var x = x + 1` the `x` on the right is the outer one.
    - A function sees its parameters, its own locals and the globals, but not
      the locals of the code around it.
    - Slots are reused: when a block ends, the next declarations take over
      its slots. */
namespace resolver {

/** Resolves a whole program. */
void resolve (Program& program);

/** Resolves an expression run on its own, at the top level. */
void resolve (Expr& expr);

} // namespace resolver
