// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>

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
    - `function name() ... end` declares the name first, so a local function
      can call itself. `var name = function() ... end` doesn't: there the name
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
    outside of, since the loop can go round to it again.

    Modules: a file's top-level names are its own. Each module's are
    renamed to global names that start with the module's name, so
    `lowpass` at the top level of filters.biquad is the global
    `filters.biquad.lowpass`, and modules can't clash with each other or with
    the script. Code that imports one reaches those same globals: the
    resolver rewrites `biquad.lowpass`, and a name brought in with `from`, to
    the global's name. After the resolver, a module's names are ordinary
    globals to everything else. */
namespace resolver {

/** What a module gives the files that import it: each exported name, and
    the global name it's renamed to. */
struct Module {
    std::string name;                                    // its dotted name, such as filters.biquad
    std::unordered_map<std::string, std::string> values; // exported variables and functions
    std::unordered_map<std::string, std::string> types;  // exported type names
};

/** Every module loaded so far, by name, and the names every file sees, such
    as print. A file's imports have to be loaded before it's resolved. */
struct Context {
    const std::unordered_map<std::string, Module>& modules;
    const std::unordered_set<std::string>& builtins;
};

/** What a script run directly has imported. Kept between runs, so a later
    run, such as the next line in the console, sees earlier imports. */
struct Imports {
    struct Name {
        std::string global; // the global it is
        std::string module; // the module it's from
    };
    std::unordered_map<std::string, const Module*> modules; // `import a.b as c`: c
    std::unordered_map<std::string, Name> values;           // `from a.b import x`: x
    std::unordered_map<std::string, Name> types;            // `from a.b import T`: T
};

/** Resolves a whole program, with no imports. */
void resolve (Program& program);

/** Resolves a script run directly, adding its imports to `imports`. */
void resolve (Program& program, Imports& imports, const Context& context);

/** Resolves a module, and gives what it exports. */
Module resolve_module (Program& program, const std::string& name, const Context& context);

/** Resolves an expression run on its own, at the top level. */
void resolve (Expr& expr);

/** Resolves an expression run on its own, at the top level of a script. */
void resolve (Expr& expr, const Imports& imports);

} // namespace resolver

} // namespace lui
